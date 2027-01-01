// Ownership_FieldPaths.cpp — §39.2 *Field paths*, §39.3 *Use after a certain end*
// (v0.387, #7434).
//
// A borrow read out of an owned field refers to the field's value, and that value may
// move to a new holder while the borrow lives. So each source of a local borrow is a
// path, a root and the owned fields read from it, and a `move` rewrites it. Two checks
// read the paths:
//
//   * a transfer of an owned value is an error while a live borrow has a source that
//     begins with it (§39.2 *What a field path freezes*);
//   * a use of a borrow is an error where the value of every source it has was certainly
//     disposed (§39.3 *Use after a certain end*).
//
// THE SHAPE OF THE PASS. A forward dataflow over one body, apart from the main ownership
// dataflow and its holder sources, which the spec keeps apart too. Sources are sets with
// the union at a join and a fixpoint at a loop. The operations on them (`taken`, `stored`,
// `displace`, `handOver`, `unseen`, `forget`) are those of the kernel model of proposal
// 0220, docs/research/soundness/bzcore-l1/bzcore.py under `K5_paths`, and carry its names.
// A transfer does not look for later uses: it marks the sources it takes (`Sent`), and a
// use that meets such a mark reports the transfer, which is the same set of programs.
//
// WHAT IS ASKED OF THE MAIN PASS (FieldPaths.hpp, `FieldPathQueries`). Whether a value
// can hold a borrow at all is §3.6's holds-borrows property and the main pass's
// predicate for it; whether an argument is given to an `owned` formal is that pass's
// owned-sink classifier. A value whose type holds no borrow has no source here (`eval`,
// `bind`): an `int` read from a collection, a record of values, a `string`. Which
// operands a call's result may be a borrow of is §36.5's table, read from the signature
// by the walk that the main pass has for a bare `T` return; and a closure passed to a
// call is read where the main pass reads one (§39.3, a call-bounded formal).
//
// THE BINDING ITSELF. A borrow whose source still names the binding it was read under is
// frozen by the consume-site freeze of §39.2, which the main pass decides from the stores
// it records. That record is by ranges of the text, and it drops a store that does not run
// on every path into a local that holds borrows (a record, a choice, an inline array, a
// span), and what is read out of such a local. Here the same local has the union over the
// paths (*Field paths* clause 4), so a consume of the binding marks those sources too
// (`consumed`), and the transfer is reported where the main pass has reported nothing for
// the statement.
//
// CONTROL FLOW. `tries_` and `loops_` are stacks of what the walk is inside. A `break`,
// `continue` or `return` runs the `finally` parts it leaves, each under the context of
// its own `try` statement (`Limits`), so a jump or a loop in such a part resolves as the
// text says. The stacks are indexed, never iterated, across a nested walk: a walk may
// push on them. An exception reaches the handlers of the innermost `try`; a `return`
// and a `yield` reach only its `finally`.
//
// NOT FOLLOWED, each left to run time as before: what a pattern binds, what an owned
// iterator, enumerator or task carries, a value moved out of a collection slot, and the
// trust-admission lines of §39.5 clause 5. A source this file cannot follow is unknown,
// which rejects nothing.

#include <algorithm>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "ast/Node.hpp"
#include "common/BuiltinRegistry.hpp"
#include "common/OwnershipFacts.hpp"
#include "ownership/ExprWalker.hpp"
#include "ownership/FieldPaths.hpp"
#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"
#include "support/Diagnostic.hpp"

namespace bezel::ownership {

namespace {

// A place's root: a local's declaration, a parameter's symbol, `this`, the symbol of a
// static field, or the expression whose owned value has no name yet.
using Root = const void*;
const char kThis = 0;

constexpr std::size_t kLongestPath = 8;  // §39.2 *Field paths* clause 8
// A borrow that walks a tree gets a source for every path below its root, k^8 of them for
// k owned fields. Past this many its paths are cut shorter, which refuses less.
constexpr std::size_t kMostSources = 64;

struct Source {
    enum class Kind {
        Live,     // the value at `root.fields`, or something inside it
        Unknown,  // a value whose place is not known
        Null,     // no value: the borrow may be `null`
        Ended,    // the value was certainly disposed
        Sent,     // the value was transferred while this source named it
    };
    Kind kind = Kind::Live;
    Root root = nullptr;
    std::vector<const sema::FieldSymbol*> fields;
    bool inside = false;  // the value itself or anything it holds
    bool sure = true;     // no unseen code can have replaced the value since the read
    bool held = false;    // was sure where the right-hand side of an overwrite began
    Root origin = nullptr;  // the root the value was read under
    std::string read;       // the field it was read from, as written
    SourceLocation readAt;
    SourceLocation movedAt{};  // the `move` that took the value out of a field
    std::string by;  // the operation that ended or transferred it
    SourceLocation at;

    auto key() const { return std::tie(kind, root, fields, inside, sure, held, origin); }
    auto rest() const { return std::pair(read.empty(), at.offset); }
    // For the diagnostic only: of two equal sources the first in the text is quoted.
    auto quoted() const { return std::tie(readAt.offset, movedAt.offset, read, by); }
    bool operator<(const Source& o) const {
        return key() < o.key() || (key() == o.key() && rest() < o.rest());
    }
    bool operator==(const Source& o) const { return key() == o.key() && rest() == o.rest(); }
};

class Sources {
public:
    Sources() = default;
    Sources(std::initializer_list<Source> of) { insert(of.begin(), of.end()); }
    void insert(Source s) {
        const auto [at, fresh] = set_.insert(s);
        if (fresh || !(s.quoted() < at->quoted())) return;
        set_.erase(at);
        set_.insert(std::move(s));
    }
    template <class It>
    void insert(It from, It to) {
        for (; from != to; ++from) insert(*from);
    }
    void erase(const Source& s) { set_.erase(s); }
    auto begin() const { return set_.begin(); }
    auto end() const { return set_.end(); }
    bool empty() const { return set_.empty(); }
    std::size_t size() const { return set_.size(); }
    bool operator==(const Sources& o) const { return set_ == o.set_; }

private:
    std::set<Source> set_;
};

struct Local {
    enum class State { Unset, Owned, Maybe, Moved, Borrow };
    State state = State::Unset;
    Sources sources;                           // of a borrow
    std::set<const sema::Symbol*> captures;    // of a function value
    bool exposed = false;  // unseen code can have reached the owned value (§39.5)
    bool stale = false;    // unseen code ran while the borrow was reachable
    std::size_t longest = kLongestPath;  // of the paths it may have; it only shrinks
    bool operator==(const Local& o) const {
        return state == o.state && sources == o.sources && captures == o.captures &&
               exposed == o.exposed && stale == o.stale && longest == o.longest;
    }
};

Source cut(Source s, std::size_t longest = kLongestPath) {
    if (s.fields.size() > longest) {
        s.fields.resize(longest);
        s.inside = true;
        s.sure = false;
    }
    return s;
}

void limit(Local& l) {
    const auto cutTo = [&](std::size_t longest) {
        Sources out;
        for (const Source& s : l.sources) out.insert(cut(s, longest));
        l.sources = std::move(out);
    };
    if (l.longest < kLongestPath) cutTo(l.longest);
    while (l.sources.size() > kMostSources && l.longest > 0) cutTo(--l.longest);
}

// Pairs of a borrow and an owned local (§39.5). Code that the body does not show pairs
// every borrow it may reach with every owned local it may reach, at each call, so the
// owned ones are a sorted vector: adding those that are there already costs one pass.
class Pairs {
public:
    void insert(Root borrow, Root owned) { insert(borrow, std::vector<Root>{owned}); }
    void insert(Root borrow, const std::vector<Root>& sorted) {
        if (sorted.empty()) return;
        std::vector<Root>& have = of_[borrow];
        if (have == sorted ||
            std::includes(have.begin(), have.end(), sorted.begin(), sorted.end(), Less{}))
            return;
        std::vector<Root> all;
        all.reserve(have.size() + sorted.size());
        std::set_union(have.begin(), have.end(), sorted.begin(), sorted.end(),
                       std::back_inserter(all), Less{});
        have = std::move(all);
    }
    void insert(const Pairs& o) {
        for (const auto& [borrow, owned] : o.of_) insert(borrow, owned);
    }
    bool has(Root borrow, Root owned) const {
        const auto at = of_.find(borrow);
        return at != of_.end() &&
               std::binary_search(at->second.begin(), at->second.end(), owned, Less{});
    }
    std::vector<Root> ownedOf(Root borrow) const {
        const auto at = of_.find(borrow);
        return at == of_.end() ? std::vector<Root>{} : at->second;
    }
    std::vector<Root> borrowsWith(Root owned) const {
        std::vector<Root> out;
        for (const auto& [borrow, all] : of_)
            if (std::binary_search(all.begin(), all.end(), owned, Less{}))
                out.push_back(borrow);
        return out;
    }
    void erase(Root root) {
        of_.erase(root);
        std::erase_if(of_, [&](auto& entry) {
            auto& all = entry.second;
            const auto at = std::lower_bound(all.begin(), all.end(), root, Less{});
            if (at != all.end() && *at == root) all.erase(at);
            return all.empty();
        });
    }
    void clear() { of_.clear(); }
    bool operator==(const Pairs& o) const { return of_ == o.of_; }

private:
    using Less = std::less<Root>;
    std::map<Root, std::vector<Root>> of_;
};

struct Flow {
    bool reachable = true;
    std::map<Root, Local> locals;
    Pairs pairs;
    bool operator==(const Flow& o) const {
        return reachable == o.reachable && locals == o.locals && pairs == o.pairs;
    }
};

void joinInto(Flow& into, const Flow& other) {
    if (!other.reachable) return;
    if (!into.reachable) {
        into = other;
        return;
    }
    for (const auto& [root, theirs] : other.locals) {
        const auto [at, fresh] = into.locals.try_emplace(root, theirs);
        if (fresh) continue;
        Local& mine = at->second;
        using State = Local::State;
        if (mine.state != theirs.state) {
            if (mine.state == State::Borrow || theirs.state == State::Borrow)
                mine.state = State::Borrow;
            else if (mine.state == State::Unset || theirs.state == State::Unset)
                mine.state = std::max(mine.state, theirs.state);
            else
                mine.state = State::Maybe;
        }
        mine.sources.insert(theirs.sources.begin(), theirs.sources.end());
        mine.longest = std::min(mine.longest, theirs.longest);
        limit(mine);
        mine.captures.insert(theirs.captures.begin(), theirs.captures.end());
        mine.exposed = mine.exposed || theirs.exposed;
        mine.stale = mine.stale || theirs.stale;
    }
    into.pairs.insert(other.pairs);
}

// What an expression gives.
struct Value {
    Sources sources;
    std::set<const sema::Symbol*> captures;
    Root named = nullptr;   // the variable it is a plain read of
    Root hidden = nullptr;  // the owned value it hands over, which has no name yet
    Root movedFrom = nullptr;  // the local that `hidden` was moved out of just here
    std::string text;
};

const ast::Expr* peel(const ast::Expr* e) {
    while (e) {
        if (const auto* bang = dynamic_cast<const ast::PostfixBangExpr*>(e))
            e = bang->operand.get();
        else if (const auto* cast = dynamic_cast<const ast::TypeTestExpr*>(e);
                 cast && cast->op == "as")
            e = cast->operand.get();
        else
            break;
    }
    return e;
}

bool hasModifier(const sema::MemberSymbol& m, std::string_view want) {
    return std::find(m.modifiers.begin(), m.modifiers.end(), want) != m.modifiers.end();
}

bool begins(const Source& s, const Source& place) {
    return s.kind == Source::Kind::Live && s.root == place.root &&
           s.fields.size() >= place.fields.size() &&
           std::equal(place.fields.begin(), place.fields.end(), s.fields.begin());
}

Source unknownSource() {
    Source s;
    s.kind = Source::Kind::Unknown;
    s.inside = true;
    s.sure = false;
    return s;
}

class FieldPaths {
public:
    FieldPaths(sema::SemaContext& ctx, const FieldPathQueries& queries,
               bool allowParamRoots, const ast::LambdaExpr* lambda)
        : ctx_(ctx),
          queries_(queries),
          allowParamRoots_(allowParamRoots),
          lambda_(lambda) {}

    // `named` are the parameters and outer variables the body names. `value` is the
    // body of an expression-bodied member, read as `return value;`.
    void run(const StmtList* body, const ast::Expr* value,
             const std::unordered_set<Root>& unstable,
             const std::vector<const sema::Symbol*>& named) {
        unstable_ = unstable;
        Flow st;
        // Every path into the body has them, so a join never meets one on one side only.
        for (const sema::Symbol* s : named) localOf(*s, st);
        if (body) {
            block(*body, st);
        } else if (value) {
            scopes_.emplace_back();
            returned(value, value->span.begin, st);
            scopes_.pop_back();
        }
        if (!gaveUp_) report();
    }

private:
    using State = Local::State;

    // ---- types -------------------------------------------------------------

    // Whether it is proven that a value of type `t` is, or holds, a borrow: one of the
    // types that §39.1 names as able to carry one, read after substitution, or a
    // move-only value. A value of any other type has no source here, whatever it was
    // computed from and whatever produced it: a value type that holds none, a bare type
    // parameter, a type the compiler cannot name the kind of.
    bool holdsBorrow(const sema::TypeRef* t) const { return queries_.holdsBorrow(t); }

    // A function value that a field, a property, an indexer or the call of a method
    // gives "carries the empty set" (§39.1 provenance clauses 4 and 5).
    static bool isFunction(const sema::TypeRef* t) {
        return t && t->kind == sema::TypeRef::Kind::Function;
    }

    // A primitive value, a `string` or the unit value: evaluating, storing or dropping
    // one runs no code that the body does not show, and it refers to no object.
    static bool isPlainValue(const sema::TypeRef* t) {
        if (!t) return false;
        if (t->kind == sema::TypeRef::Kind::Unit) return true;
        return t->kind == sema::TypeRef::Kind::Primitive &&
               t->primitive != sema::PrimitiveType::Object &&
               t->primitive != sema::PrimitiveType::None;
    }

    bool isMoveOnly(const sema::TypeRef* t) {
        const char* kind = nullptr;
        return t && common::isMoveOnlyValueType(t, ctx_, kind);
    }

    // §39.3 *Use after a certain end* clause 4: an end other than an explicit disposal
    // is certain only for a value that is not runtime-managed there, so not at `Object`,
    // an interface or a type parameter, and a move-only value has no certain end. Of the
    // types without a declaration in this compilation, only a built-in class is known
    // to be none of those.
    bool endsCertainly(const sema::TypeRef* t, bool explicitCall) {
        if (!t || t->kind != sema::TypeRef::Kind::Named || isMoveOnly(t)) return false;
        if (explicitCall) return true;
        if (t->isResolvedTypeParam()) return false;
        if (t->declaration)
            return t->declaration->kind == ast::TypeDeclKind::Class &&
                   !t->declaration->isValueBuiltin;
        const std::string_view head = t->headName();
        return common::isVtableLessBuiltinClassName(head) &&
               !sema::isValueBuiltinByName(head);
    }

    // An owned instance field of a class; one of a move-only type owns its value
    // without the modifier (§15.3).
    bool ownsItsValue(const sema::FieldSymbol& f, const ast::Expr& read) {
        if (f.posParam || !f.parent || f.parent->kind != ast::TypeDeclKind::Class ||
            hasModifier(f, "static"))
            return false;
        return hasModifier(f, "owned") || isMoveOnly(ctx_.exprType(read));
    }

    // ---- the facts ---------------------------------------------------------

    static Root rootOf(const sema::Symbol* s) {
        if (dynamic_cast<const sema::LocalSymbol*>(s))
            return s->decl ? static_cast<Root>(s->decl) : s;
        if (dynamic_cast<const sema::ParameterSymbol*>(s)) return s;
        return nullptr;
    }

    // The type that the local or the parameter was declared with or, for a local with
    // no written type, that its initializer gave it. Null where none is recorded.
    const sema::TypeRef* declaredType(const sema::Symbol& s) const {
        if (const auto* l = dynamic_cast<const sema::LocalSymbol*>(&s)) return l->declType;
        const auto* const p = dynamic_cast<const sema::ParameterSymbol*>(&s);
        if (!p) return nullptr;
        if (p->resolvedDeclType) return p->resolvedDeclType;
        return p->declType ? ctx_.resolvedType(*p->declType) : nullptr;
    }

    // The local or parameter `s`. The parameters, and for a lambda the variables of the
    // body around it, are made before the walk (`run`); any other name met for the first
    // time is one bound by a form this pass does not follow.
    Local& localOf(const sema::Symbol& s, Flow& st) {
        const Root root = rootOf(&s);
        const auto [at, fresh] = st.locals.try_emplace(root);
        if (!fresh) return at->second;
        Local& l = at->second;
        const auto* param = dynamic_cast<const sema::ParameterSymbol*>(&s);
        if (param && param->modifier == "owned") {
            l.state = State::Owned;
            l.exposed = true;
            return l;
        }
        // A name whose declared type is not proven to carry a borrow names none. Where
        // no type is recorded for the name, each read of it asks (`eval`).
        const sema::TypeRef* const type = declaredType(s);
        if (type && !holdsBorrow(type)) return l;
        l.state = State::Borrow;
        const bool outer =
            lambda_ && s.decl &&
            (s.decl->span.begin.offset < lambda_->span.begin.offset ||
             s.decl->span.begin.offset >= lambda_->span.end.offset);
        if ((param && allowParamRoots_ &&
             (param->modifier.empty() || param->modifier == "scoped")) ||
            (!param && outer)) {
            Source self;
            self.root = root;
            l.sources = {self};
        } else {
            l.sources = {unknownSource()};
            loose_.insert(root);
        }
        return l;
    }

    static bool isOwned(Root root, const Flow& st) {
        const auto at = st.locals.find(root);
        return at != st.locals.end() && (at->second.state == State::Owned ||
                                         at->second.state == State::Maybe);
    }
    static bool isExposed(Root root, const Flow& st) {
        const auto at = st.locals.find(root);
        return at != st.locals.end() && at->second.exposed;
    }

    static bool reachable(const Local& borrow, const Flow& st) {
        return std::any_of(borrow.sources.begin(), borrow.sources.end(),
                           [&](const Source& s) {
                               return s.kind == Source::Kind::Unknown ||
                                      (s.kind == Source::Kind::Live &&
                                       (!isOwned(s.root, st) || isExposed(s.root, st)));
                           });
    }

    template <class Fn>
    static void eachBorrow(Flow& st, Fn&& fn) {
        for (auto& [root, l] : st.locals)
            if (l.state == State::Borrow) fn(root, l);
    }

    // The name `root` is declared or given another value: what named it is unknown.
    static void forget(Root root, Flow& st) {
        st.pairs.erase(root);
        const auto named = [&](const Source& s) {
            return s.kind == Source::Kind::Live && s.root == root;
        };
        eachBorrow(st, [&](Root b, Local& l) {
            if (b == root || std::none_of(l.sources.begin(), l.sources.end(), named)) return;
            Sources out;
            for (const Source& s : l.sources) out.insert(named(s) ? unknownSource() : s);
            l.sources = std::move(out);
        });
    }

    // Code the body does not show ran (§39.5 clause 5).
    static void unseen(Flow& st) {
        std::vector<Root> exposed;
        for (const auto& [root, l] : st.locals)
            if (isOwned(root, st) && l.exposed) exposed.push_back(root);
        const auto replaced = [](const Source& s) {
            return s.kind == Source::Kind::Live && !s.fields.empty() && s.sure;
        };
        eachBorrow(st, [&](Root b, Local& l) {
            if (!reachable(l, st)) return;
            l.stale = true;
            st.pairs.insert(b, exposed);
            if (std::none_of(l.sources.begin(), l.sources.end(), replaced)) return;
            Sources out;
            for (Source s : l.sources) {
                if (replaced(s)) s.sure = false;
                out.insert(std::move(s));
            }
            l.sources = std::move(out);
        });
    }

    static bool certain(const Sources& places) {
        return places.size() == 1 && places.begin()->kind == Source::Kind::Live &&
               !places.begin()->inside;
    }

    // The value at one of `places` was disposed. `holder` is the borrow the field was
    // written through, which the write does not touch.
    static void displace(const Sources& places, Root holder, bool ends,
                         const std::string& by, SourceLocation loc, Flow& st) {
        const bool sure = certain(places);
        eachBorrow(st, [&](Root b, Local& l) {
            if (b == holder) return;
            Sources out;
            for (const Source& s : l.sources) {
                const auto hit =
                    std::find_if(places.begin(), places.end(), [&](const Source& p) {
                        return begins(s, p) &&
                               (!p.fields.empty() || !s.fields.empty() || b != p.root);
                    });
                if (hit == places.end() || !sure) out.insert(s);
                if (hit == places.end()) continue;
                if (ends && sure && !s.inside && (s.sure || s.held) && hit->sure &&
                    s.fields.size() == hit->fields.size() && !s.read.empty()) {
                    Source ended = s;
                    ended.kind = Source::Kind::Ended;
                    ended.held = false;
                    ended.by = by;
                    ended.at = loc;
                    out.insert(std::move(ended));
                } else {
                    out.insert(unknownSource());
                }
            }
            l.sources = std::move(out);
        });
    }

    // The owned local `taker` takes the value at one of `places`, a field of `holder`.
    static void taken(Root taker, const Sources& places, Root holder, SourceLocation loc,
                      Flow& st) {
        const bool sure = certain(places);
        for (const Source& p : places)
            if (p.kind != Source::Kind::Live || !isOwned(p.root, st) ||
                isExposed(p.root, st))
                st.locals[taker].exposed = true;
        eachBorrow(st, [&](Root b, Local& l) {
            if (b == holder) return;
            bool may = std::any_of(places.begin(), places.end(), [&](const Source& p) {
                return st.pairs.has(b, p.root);
            });
            Sources out;
            for (const Source& s : l.sources) {
                bool hit = false;
                for (const Source& p : places) {
                    if (!begins(s, p)) continue;
                    hit = true;
                    Source follows = s;
                    follows.root = taker;
                    follows.movedAt = loc;
                    follows.fields.assign(s.fields.begin() +
                                              static_cast<std::ptrdiff_t>(p.fields.size()),
                                          s.fields.end());
                    follows.sure = s.sure && sure && p.sure;
                    out.insert(std::move(follows));
                }
                if (hit && sure) continue;
                out.insert(s);
                if (s.kind != Source::Kind::Live && s.kind != Source::Kind::Unknown)
                    continue;
                for (const Source& p : places) {
                    if (begins(s, p)) continue;
                    if (s.kind == Source::Kind::Live && s.root == p.root)
                        may = may || s.inside || (!s.fields.empty() && l.stale);
                    else
                        may = may || l.stale || s.kind == Source::Kind::Unknown ||
                              !isOwned(p.root, st) || !isOwned(s.root, st);
                }
            }
            if (may) {
                st.pairs.insert(b, taker);
                Sources unsure;
                for (Source s : out) {
                    if (s.kind == Source::Kind::Live) s.sure = false;
                    unsure.insert(std::move(s));
                }
                out = std::move(unsure);
            }
            l.sources = std::move(out);
        });
    }

    // `to` owns what the owned local `from` held.
    static void handOver(Root to, Root from, Flow& st) {
        if (to == from) return;
        Local& taker = st.locals[to];
        taker.state = State::Owned;
        taker.exposed = taker.exposed || isExposed(from, st);
        for (Root b : st.pairs.borrowsWith(from)) st.pairs.insert(b, to);
        eachBorrow(st, [&](Root, Local& l) {
            Sources out;
            for (Source s : l.sources) {
                if (s.kind == Source::Kind::Live && s.root == from) s.root = to;
                out.insert(std::move(s));
            }
            l.sources = std::move(out);
        });
        leave(from, st);
    }

    // The owned value of `from` is elsewhere now.
    static void leave(Root from, Flow& st) {
        forget(from, st);
        const auto at = st.locals.find(from);
        if (at == st.locals.end()) return;
        at->second = Local{};
        at->second.state = State::Moved;
    }

    // The owned value of `from` was stored at `places`, which held another before.
    // `around` is what the holder lies inside, `holder` the borrow it was stored through.
    static void stored(const Sources& places, const Sources& around, Root holder,
                       Root from, Flow& st) {
        const std::vector<Root> paired = st.pairs.borrowsWith(from);
        std::vector<Root> near = st.pairs.ownedOf(holder);
        std::erase(near, from);
        for (Root b : paired) st.locals[b].stale = true;
        for (const Source& p : places) {
            if (p.kind != Source::Kind::Live || !isOwned(p.root, st)) continue;
            for (Root b : paired) st.pairs.insert(b, p.root);
            if (isExposed(from, st)) st.locals[p.root].exposed = true;
        }
        const bool sure = certain(places);
        eachBorrow(st, [&](Root b, Local& l) {
            Sources out;
            for (const Source& s : l.sources) {
                if (s.kind != Source::Kind::Live || s.root != from) {
                    out.insert(s);
                    continue;
                }
                if (places.empty()) out.insert(unknownSource());
                for (const Source& p : places) {
                    Source follows = s;
                    follows.root = p.root;
                    follows.fields = p.fields;
                    follows.fields.insert(follows.fields.end(), s.fields.begin(),
                                          s.fields.end());
                    follows.sure = s.sure && sure && p.sure;
                    out.insert(cut(std::move(follows)));
                }
                for (Source a : around) {
                    a.origin = s.origin;
                    a.read = s.read;
                    a.readAt = s.readAt;
                    out.insert(std::move(a));
                }
                st.pairs.insert(b, near);
            }
            l.sources = std::move(out);
            limit(l);
        });
        leave(from, st);
    }

    // The value of `from` left the body's view, or was disposed by an overwrite of the
    // binding that holds it: *What a field path freezes*. A borrow read under the local
    // that is transferred, `holder`, has that local as its holder source, and the main
    // pass judges the transfer by it; this pass judges the sources that a `move` or a
    // store rewrote, which name a local other than the one the borrow was read under.
    //
    // A `using var` over a borrow keeps it live to the end of its scope, "exactly as if
    // it were used at every point up to that end" (§37.4): the transfer is its own
    // surviving use there.
    void send(Root from, Root holder, const std::string& by, SourceLocation loc,
              Flow& st) {
        eachBorrow(st, [&](Root b, Local& l) {
            const auto pin = pins_.find(b);
            Sources out;
            for (Source s : l.sources) {
                if (s.kind == Source::Kind::Live && s.root == from && s.origin &&
                    s.origin != from && s.origin != holder) {
                    s.kind = Source::Kind::Sent;
                    s.by = by;
                    s.at = loc;
                    if (pin != pins_.end() && st.reachable)
                        frozen_.push_back({loc, by, pin->second, s.read, s.readAt,
                                           s.movedAt, loc, /*pinned=*/true});
                }
                out.insert(std::move(s));
            }
            l.sources = std::move(out);
        });
    }

    // A source that still names the binding the value was read under: the value itself,
    // a field of it, or something inside either.
    static bool underItsBinding(const Source& s) { return !s.origin || s.origin == s.root; }

    // The owned binding `root` is consumed where the consume is frozen: a transfer of
    // its value (K3.1-K3.4, K3.12) or an overwrite that disposes it (K3.11, K5.2). "A
    // live local of a value type that holds borrows ... counts as a live local borrow of
    // every held borrow's source" (§39.2), and what a local holds at a point is the union
    // over the paths that reach it (*Field paths* clause 4; §9.7: "read with one source
    // set"). So every borrow that may refer to the value on some path here is marked,
    // whatever store gave it the source and wherever that store stands: in an arm, in a
    // loop, at a call's result, a copy or a `with`. The main pass asks the same question
    // of the stores it records, and its answer is reported where it has one (`report`).
    void consumed(Root root, const std::string& by, SourceLocation loc, Flow& st) {
        if (!isOwned(root, st)) return;
        eachBorrow(st, [&](Root b, Local& l) {
            const auto pin = pins_.find(b);
            Sources out;
            for (Source s : l.sources) {
                if (s.kind == Source::Kind::Live && s.root == root && underItsBinding(s)) {
                    s.kind = Source::Kind::Sent;
                    s.by = by;
                    s.at = loc;
                    if (pin != pins_.end() && st.reachable)
                        frozen_.push_back({loc, by, pin->second, s.read, s.readAt,
                                           s.movedAt, loc, /*pinned=*/true,
                                           /*whole=*/true});
                }
                out.insert(std::move(s));
            }
            l.sources = std::move(out);
        });
    }

    void transfer(const Value& v, SourceLocation loc, Flow& st) {
        if (!v.hidden) return;
        send(v.hidden, v.movedFrom, v.text, loc, st);
        leave(v.hidden, st);
        st.locals.erase(v.hidden);
        // K5 clause 5 (v0.388): a handler is entered "with each state that the statement
        // reaches before it completes". The rest of the statement may raise with the
        // value gone and with every local as it was.
        noteThrowPoint(st);
    }

    // ---- values ------------------------------------------------------------

    static Sources insideOf(const Sources& sources) {
        Sources out;
        for (Source s : sources) {
            if (s.kind == Source::Kind::Ended || s.kind == Source::Kind::Null) continue;
            if (s.kind == Source::Kind::Live) {
                s.inside = true;
                s.sure = false;
            }
            out.insert(std::move(s));
        }
        return out;
    }

    // What `v` may refer to, its captures included.
    Sources allOf(const Value& v, Flow& st) {
        Sources out = v.sources;
        for (const sema::Symbol* s : v.captures) {
            const Sources held = insideOf(sourcesOf(*s, st));
            out.insert(held.begin(), held.end());
        }
        if (v.hidden) {
            Source self;
            self.root = v.hidden;
            self.origin = v.hidden;
            out.insert(self);
        }
        return out;
    }

    Sources sourcesOf(const sema::Symbol& s, Flow& st) {
        const Local& l = localOf(s, st);
        if (l.state == State::Borrow) return l.sources;
        // A local that holds only `null` has no value that a read could borrow: "a
        // `null` RHS having no value to own and deciding nothing" (§36.3).
        if (l.state == State::Unset && !l.sources.empty()) return l.sources;
        Source self;
        self.root = rootOf(&s);
        self.origin = self.root;
        return {self};
    }

    void expose(const Value& v, Flow& st) {
        for (const Source& s : allOf(v, st))
            if (s.kind == Source::Kind::Live && isOwned(s.root, st))
                st.locals[s.root].exposed = true;
    }

    // An owned value that `e` hands over.
    Value fresh(const ast::Expr& e, bool exposed, Flow& st) {
        Value v;
        v.hidden = &e;
        v.text = "the value";
        Local& l = st.locals[&e];
        l = Local{};
        l.state = State::Owned;
        l.exposed = exposed;
        hidden_.push_back({&e, ctx_.exprType(e)});
        return v;
    }

    // What unseen code gave from `from`.
    Value result(const ast::Expr& e, const Sources& from, Flow& st) {
        if (!holdsBorrow(ctx_.exprType(e))) return {};
        // The producer's mode: an `owned` result and a minted frame are no borrows.
        if (common::producesFreshOwnedValue(e, ctx_) || queries_.mintsFrame(e)) {
            Value v = fresh(e, /*exposed=*/true, st);
            eachBorrow(st, [&](Root b, Local& l) {
                if (reachable(l, st)) st.pairs.insert(b, v.hidden);
            });
            return v;
        }
        if (isFunction(ctx_.exprType(e))) return {};
        Value v;
        v.sources = insideOf(from);
        if (v.sources.empty()) v.sources.insert(unknownSource());
        return v;
    }

    // The places `v.f` may name (§39.2 *Field paths* clause 1).
    Sources placesOf(const Value& v, const sema::FieldSymbol& f) {
        Sources out;
        const auto under = [&](Root root, std::vector<const sema::FieldSymbol*> fields,
                               bool sure) {
            Source p;
            p.root = root;
            p.origin = root;
            p.fields = std::move(fields);
            p.fields.push_back(&f);
            p.sure = sure && !unstable_.count(root) && !dynamicStorage(root);
            out.insert(cut(std::move(p)));
        };
        if (v.hidden) under(v.hidden, {}, true);
        for (const Source& s : v.sources) {
            if (s.kind == Source::Kind::Live && !s.inside)
                under(s.root, s.fields, s.sure);
            else if (v.named && s.kind != Source::Kind::Null)
                under(v.named, {}, v.named == &kThis || s.kind == Source::Kind::Live);
        }
        return out;
    }

    // §39.3 clause 3: only `this` and a stable local are roots of a certain end.
    bool dynamicStorage(Root root) const { return statics_.count(root) != 0; }

    // A read of the owned field `f` of `v`.
    Value readField(const ast::Expr& e, const Value& v, const sema::FieldSymbol& f,
                    std::string text) {
        Value out;
        out.text = std::move(text);
        for (Source s : placesOf(v, f)) {
            s.read = out.text;
            s.readAt = e.span.begin;
            out.sources.insert(std::move(s));
        }
        for (Source s : v.sources)
            if (s.inside && (s.kind == Source::Kind::Live ||
                             s.kind == Source::Kind::Unknown)) {
                if (s.kind == Source::Kind::Live && s.read.empty()) {
                    s.read = out.text;
                    s.readAt = e.span.begin;
                }
                out.sources.insert(std::move(s));
            }
        return out;
    }

    // ---- uses --------------------------------------------------------------

    struct Frozen {
        SourceLocation site;
        std::string transferred, borrow, read;
        SourceLocation readAt, movedAt, use;
        bool pinned = false;  // the borrow is a `using var`, live to the end of its scope
        bool whole = false;   // the source is the consumed binding itself (`consumed`)
    };
    struct Dead {
        Root borrow;
        SourceLocation use;
        std::string message;
    };

    // `reads` is `false` where the borrow is kept and not read: a transfer that it was
    // live across is an error all the same, a certain end before it is not.
    void use(const sema::Symbol& s, SourceLocation loc, Flow& st, bool reads = true) {
        std::set<Root> seen;  // two lambdas may capture each other
        use(s, loc, st, seen, reads);
    }

    void use(const sema::Symbol& s, SourceLocation loc, Flow& st, std::set<Root>& seen,
             bool reads) {
        if (!st.reachable) return;
        const Root root = rootOf(&s);
        if (!root || !seen.insert(root).second) return;
        const Local l = localOf(s, st);
        for (const sema::Symbol* c : l.captures) use(*c, loc, st, seen, reads);
        if (l.state != State::Borrow) return;
        for (const Source& from : l.sources)
            if (from.kind == Source::Kind::Sent)
                frozen_.push_back({from.at, from.by, std::string(s.name), from.read,
                                   from.readAt, from.movedAt, loc, /*pinned=*/false,
                                   underItsBinding(from)});
        // A path on which the borrow is `null` gives it no source: it "refers to no
        // value and has no source", and "Where paths join, the borrow has the sources
        // that it has on any of them" (§39.3, as #11646 ruled it).
        const auto isEnded = [](const Source& from) {
            return from.kind == Source::Kind::Ended;
        };
        const bool ended =
            reads && !unstable_.count(root) &&
            std::any_of(l.sources.begin(), l.sources.end(), isEnded) &&
            std::all_of(l.sources.begin(), l.sources.end(), [&](const Source& from) {
                return isEnded(from) || from.kind == Source::Kind::Null;
            });
        if (!ended) return;
        const Source& first = *std::min_element(
            l.sources.begin(), l.sources.end(), [&](const Source& a, const Source& b) {
                return isEnded(a) && (!isEnded(b) || a.at.offset < b.at.offset);
            });
        dead_.push_back(
            {root, loc,
             "use of `" + std::string(s.name) + "` after the value it borrows has ended: `" +
                 first.read + "` was read at line " + std::to_string(first.readAt.line) +
                 ", and that value ended with " + first.by + " at line " +
                 std::to_string(first.at.line) +
                 ", on every path to this use (§39.3 *Use after a certain end*). Use `" +
                 std::string(s.name) +
                 "` first, or keep the value in a binding that lives as long as the "
                 "borrow"});
    }

    void report() {
        std::stable_sort(dead_.begin(), dead_.end(), [](const Dead& a, const Dead& b) {
            return a.use.offset < b.use.offset;
        });
        std::stable_sort(frozen_.begin(), frozen_.end(),
                         [](const Frozen& a, const Frozen& b) {
                             return std::tie(a.site.offset, a.use.offset, a.borrow,
                                             a.readAt.offset) <
                                    std::tie(b.site.offset, b.use.offset, b.borrow,
                                             b.readAt.offset);
                         });
        const auto reported = [&](SourceLocation at) {
            const auto& all = ctx_.diagnostics().diagnostics();
            return std::any_of(all.begin(), all.end(), [&](const Diagnostic& d) {
                return d.severity == Severity::Error && d.location.offset == at.offset;
            });
        };
        // The main pass refuses a consume of the root itself, by the holder source.
        const auto refusedAsConsume = [&](const Frozen& f) {
            const auto& all = ctx_.diagnostics().diagnostics();
            const std::string consume = "cannot consume `" + f.transferred + "` here";
            return std::any_of(all.begin(), all.end(), [&](const Diagnostic& d) {
                return d.severity == Severity::Error && d.location.line == f.site.line &&
                       d.location.offset >= f.site.offset && d.message.rfind(consume, 0) == 0;
            });
        };
        // Of a consume of the binding itself the main pass has the first word: where it
        // refused the statement, by this rule or by another, nothing is added.
        const auto refusedOnItsLine = [&](const Frozen& f) {
            const auto& all = ctx_.diagnostics().diagnostics();
            return std::any_of(all.begin(), all.end(), [&](const Diagnostic& d) {
                return d.severity == Severity::Error && d.location.line == f.site.line;
            });
        };
        std::set<std::pair<std::size_t, std::string>> sites;
        for (const Frozen& f : frozen_) {
            if (!sites.insert({f.site.offset, f.borrow}).second || refusedAsConsume(f)) continue;
            const bool named = !f.read.empty();
            // An operand of the call that makes the transfer has no name.
            const bool operand = f.borrow.empty();
            if (f.whole) {
                if (refusedOnItsLine(f)) continue;
                ctx_.diagnostics().report(
                    Severity::Error, f.site,
                    "cannot consume `" + f.transferred + "` here: " +
                        (operand ? std::string("an earlier operand of the same call")
                                 : "`" + f.borrow + "`") +
                        " may hold a borrow of its value on a path to this point" +
                        (f.pinned ? std::string(", and the `using var` keeps it live to "
                                                "the end of its scope")
                                  : (operand ? ", and the call uses it at line "
                                             : ", and is used later at line ") +
                                        std::to_string(f.use.line)) +
                        " (§39.2: a local that holds borrows is a live borrow of every "
                        "source it has, the union over the paths; consume-site freeze). " +
                        (f.pinned ? std::string("Consume the value after that scope")
                         : operand
                             ? std::string("Consume the value in a statement of its own")
                             : "Use `" + f.borrow + "` first, or give it another value "
                                                     "before the consume"));
                continue;
            }
            ctx_.diagnostics().report(
                Severity::Error, f.site,
                "cannot transfer or overwrite `" + f.transferred + "`: " +
                    (operand ? std::string("an earlier operand of the same call")
                             : "`" + f.borrow + "`") +
                    (named ? ", read from `" + f.read + "` at line " +
                                 std::to_string(f.readAt.line) + ","
                           : std::string()) +
                    " refers to this value or to something inside it" +
                    (f.movedAt.line ? ", which the `move` at line " +
                                          std::to_string(f.movedAt.line) +
                                          " took out of the field,"
                                    : std::string(",")) +
                    (f.pinned ? std::string(" and the `using var` keeps it live to the "
                                            "end of its scope")
                              : (operand ? " and the call uses it at line "
                                         : " and is used later at line ") +
                                    std::to_string(f.use.line)) +
                    " (§39.2 *What a field path freezes*). " +
                    (f.pinned ? std::string("Transfer the value after that scope")
                     : operand ? std::string("Transfer the value in a statement of its own")
                               : "Use `" + f.borrow + "` first" +
                                     (named ? ", or read `" + f.read +
                                                  "` again after the `move`"
                                            : std::string())));
        }
        std::set<Root> borrows;
        for (const Dead& d : dead_)
            if (borrows.insert(d.borrow).second && !reported(d.use))
                ctx_.diagnostics().report(Severity::Error, d.use, d.message);
    }

    // ---- expressions -------------------------------------------------------

    static Value join(Value a, const Value& b) {
        a.sources.insert(b.sources.begin(), b.sources.end());
        a.captures.insert(b.captures.begin(), b.captures.end());
        a.named = nullptr;
        if (a.text.empty()) a.text = b.text;
        return a;
    }

    // The value of a join `e` whose arms gave `values` in `ends`.
    Value joinArms(const ast::Expr& e, std::vector<Flow>& ends, std::vector<Value>& values,
                   Flow& st) {
        Value out;
        bool hands = false;
        for (std::size_t i = 0; i < ends.size(); ++i) {
            if (!ends[i].reachable) continue;
            if (values[i].hidden) {
                handOver(&e, values[i].hidden, ends[i]);
                ends[i].locals.erase(values[i].hidden);
                hands = true;
            }
            out = join(std::move(out), values[i]);
        }
        Flow joined;
        joined.reachable = false;
        for (const Flow& end : ends) joinInto(joined, end);
        st = std::move(joined);
        if (hands) {
            out.hidden = &e;
            hidden_.push_back({&e, ctx_.exprType(e)});
        }
        return out;
    }

    // The owned value `operand` names leaves its place for a hidden one.
    Value moved(const ast::Expr& e, const ast::Expr& operand, Flow& st) {
        const ast::Expr* const from = peel(&operand);
        const sema::Symbol* const s = ctx_.exprSymbol(*from);
        if (rootOf(s) && dynamic_cast<const ast::IdentifierExpr*>(from)) {
            use(*s, from->span.begin, st);
            Local& l = localOf(*s, st);
            if (l.state == State::Borrow) return {};
            // A move-only value also moves where no marker says so (§15.3), which this
            // pass does not follow: what such a binding holds is not known here.
            if (!isMoveOnly(ctx_.exprType(*from)))
                consumed(rootOf(s), std::string(s->name), from->span.begin, st);
            Value v = fresh(e, l.exposed, st);
            handOver(v.hidden, rootOf(s), st);
            v.movedFrom = rootOf(s);
            v.text = std::string(s->name);
            return v;
        }
        const auto* const f = dynamic_cast<const sema::FieldSymbol*>(s);
        if (!f || !ownsItsValue(*f, *from)) {
            const Value read = eval(from, st);
            expose(read, st);
            unseen(st);
            return fresh(e, /*exposed=*/true, st);
        }
        const auto [holder, text] = holderOf(*from, st);
        const Sources places = placesOf(holder, *f);
        Value v = fresh(e, /*exposed=*/places.empty(), st);
        taken(v.hidden, places, holder.named, e.span.begin, st);
        v.text = text;
        return v;
    }

    // What the field read `e` reads the field of, and the read as written.
    std::pair<Value, std::string> holderOf(const ast::Expr& e, Flow& st) {
        if (const auto* id = dynamic_cast<const ast::IdentifierExpr*>(&e))
            return {thisValue(), std::string(id->name)};
        const ast::Expr* target = nullptr;
        std::string_view member;
        if (const auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(&e)) {
            target = ma->target.get();
            member = ma->member;
        } else if (const auto* nc = dynamic_cast<const ast::NullCondMemberExpr*>(&e)) {
            target = nc->target.get();
            member = nc->member;
        }
        Value v = target ? eval(target, st) : Value{};
        std::string text = (v.text.empty() ? "…" : v.text) + "." + std::string(member);
        return {std::move(v), std::move(text)};
    }

    static Value thisValue() {
        Value v;
        Source self;
        self.root = &kThis;
        self.origin = &kThis;
        v.sources = {self};
        v.named = &kThis;
        v.text = "this";
        return v;
    }

    Value readName(const ast::IdentifierExpr& id, Flow& st) {
        if (id.name == "this") return thisValue();
        const sema::Symbol* const s = ctx_.exprSymbol(id);
        if (rootOf(s)) {
            // A closure "reads the variable when it is invoked"; of a read of the local
            // that holds it, "the position alone is not a use" (§39.3).
            const Local& l = localOf(*s, st);
            use(*s, id.span.begin, st, /*reads=*/l.captures.empty() || &id == invoked_);
            Value v;
            v.sources = sourcesOf(*s, st);
            v.captures = l.captures;
            v.named = rootOf(s);
            v.text = std::string(id.name);
            return v;
        }
        return readMember(id, s, st);
    }

    // A read of the member `s`, written `e`.
    Value readMember(const ast::Expr& e, const sema::Symbol* s, Flow& st) {
        const sema::TypeRef* const t = ctx_.exprType(e);
        if (const auto* f = dynamic_cast<const sema::FieldSymbol*>(s)) {
            if (hasModifier(*f, "static")) {
                Value v;
                if (!holdsBorrow(t) || isFunction(t)) return v;
                statics_.insert(f);
                Source self;
                self.root = f;
                self.origin = f;
                v.sources = {self};
                v.named = f;
                v.text = std::string(f->name);
                return v;
            }
            auto [holder, text] = holderOf(e, st);
            if (!holdsBorrow(t) || isFunction(t)) return {};
            if (ownsItsValue(*f, e)) return readField(e, holder, *f, std::move(text));
            Value v;
            // A component of a value type is what the value was built from.
            if (f->parent && f->parent->kind != ast::TypeDeclKind::Class)
                v.sources = insideOf(allOf(holder, st));
            if (v.sources.empty()) v.sources.insert(unknownSource());
            v.text = std::move(text);
            return v;
        }
        if (dynamic_cast<const sema::PropertySymbol*>(s)) {
            const auto [holder, text] = holderOf(e, st);
            expose(holder, st);
            unseen(st);
            Value v = result(e, allOf(holder, st), st);
            v.text = text;
            return v;
        }
        // A method reference, which holds its receiver as a lambda holds what it
        // captures (§39.2 *Field paths* clause 4, #11396); a member of a built-in type,
        // which gives the object or something inside it (clause 2); a type; a constant.
        const auto* const ma = dynamic_cast<const ast::MemberAccessExpr*>(&e);
        if (!ma || !ma->target) return {};
        const Value of = eval(ma->target.get(), st);
        Value v;
        v.sources = allOf(of, st);
        if (!dynamic_cast<const sema::MethodSymbol*>(s)) v.sources = insideOf(v.sources);
        v.text = of.text;
        return v;
    }

    // `x.Dispose()`: the owned value `x` names ends (§39.3 clause 1).
    bool dispose(const ast::Expr& e, const ast::Expr* callee,
                 const std::vector<ast::CallArgument>& args, Flow& st) {
        if (!args.empty()) return false;
        const ast::Expr* target = nullptr;
        std::string_view member;
        if (const auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(callee)) {
            target = ma->target.get();
            member = ma->member;
        } else if (const auto* nc =
                       dynamic_cast<const ast::NullCondMemberExpr*>(callee)) {
            target = nc->target.get();
            member = nc->member;
        }
        if (!target || (member != "Dispose" && member != "DisposeAsync")) return false;
        const ast::Expr* const of = peel(target);
        const sema::Symbol* const s = ctx_.exprSymbol(*of);
        const bool ends = endsCertainly(ctx_.exprType(*of), /*explicitCall=*/true);
        if (dynamic_cast<const ast::IdentifierExpr*>(of) && rootOf(s)) {
            if (localOf(*s, st).state == State::Borrow) return false;
            endOwned(rootOf(s), ends, "the disposal of `" + std::string(s->name) + "`",
                     e.span.begin, st);
        } else if (const auto* f = dynamic_cast<const sema::FieldSymbol*>(s);
                   f && ownsItsValue(*f, *of)) {
            const auto [holder, text] = holderOf(*of, st);
            displace(placesOf(holder, *f), holder.named, ends,
                     "the disposal of `" + text + "`", e.span.begin, st);
        } else {
            const Value v = eval(target, st);
            if (!v.hidden) {
                expose(v, st);
            } else {
                endOwned(v.hidden, ends, "the disposal of `" + v.text + "`",
                         e.span.begin, st);
                st.locals.erase(v.hidden);
            }
        }
        unseen(st);
        return true;
    }

    static void endOwned(Root root, bool ends, const std::string& by, SourceLocation loc,
                         Flow& st) {
        Source place;
        place.root = root;
        displace({place}, nullptr, ends && isOwnedForCertain(root, st), by, loc, st);
    }
    static bool isOwnedForCertain(Root root, const Flow& st) {
        const auto at = st.locals.find(root);
        return at != st.locals.end() && at->second.state == State::Owned;
    }

    struct Arguments {
        std::vector<Value> values;  // of the plain ones
        std::vector<std::size_t> positions;  // which argument each of them is
        // The `ref` and `out` locations: the local each names, whether it is a `ref`,
        // and which argument it is.
        struct Written {
            const ast::Expr* at;
            bool isRef;
            std::size_t position;
        };
        std::vector<Written> written;
        std::vector<std::pair<Root, std::size_t>> held;  // see `hold`
    };
    static constexpr std::size_t kReceiver = static_cast<std::size_t>(-1);

    // The value `v` of a receiver or an argument is a borrow that lives until the call
    // is made: a later argument of the same call that moves what it refers to rewrites
    // it like a local's (§39.2 *Field paths* clause 5), and the call is its use.
    void hold(const ast::Expr& e, const Value& v, std::size_t index, Arguments& into,
              Flow& st) {
        if (v.hidden || !st.reachable) return;
        Sources live;
        for (const Source& s : v.sources)
            if (s.kind == Source::Kind::Live) live.insert(s);
        if (live.empty()) return;
        Local l;
        l.state = State::Borrow;
        l.sources = std::move(live);
        st.locals[&e] = std::move(l);
        into.held.push_back({&e, index});
    }

    // The call that the operands were evaluated for is made at `loc`. Each operand gets
    // the sources it has now.
    void release(Arguments& args, Value* receiver, SourceLocation loc, Flow& st) {
        for (const auto& [root, index] : args.held) {
            const auto at = st.locals.find(root);
            if (at == st.locals.end()) continue;
            if (st.reachable) {
                for (const Source& from : at->second.sources)
                    if (from.kind == Source::Kind::Sent)
                        frozen_.push_back({from.at, from.by, "", from.read, from.readAt,
                                           from.movedAt, loc, /*pinned=*/false,
                                           underItsBinding(from)});
                Value* const v = index == kReceiver ? receiver : &args.values[index];
                if (v) {
                    Sources now;
                    for (const Source& s : v->sources)
                        if (s.kind != Source::Kind::Live) now.insert(s);
                    for (const Source& s : at->second.sources)
                        if (s.kind != Source::Kind::Sent) now.insert(s);
                    v->sources = std::move(now);
                }
            }
            forget(root, st);
            st.locals.erase(root);
        }
        args.held.clear();
    }

    // The arguments of the call, `new` or index expression `of`, evaluated in order.
    // An owned value in hand is transferred where the formal it binds takes ownership.
    // Where the formal is known not to, the value is lent, and ends with the full
    // expression. Where no formal is known the value is read as transferred: a later
    // use of a borrow of it is an error either way, unless the value is one that has
    // no certain end (§39.3 clause 4), and such a value is seldom lent unnamed.
    Arguments arguments(const ast::Expr* of, const std::vector<ast::CallArgument>& args,
                        Flow& st, Arguments out = {}) {
        for (std::size_t i = 0; i < args.size(); ++i) {
            const ast::CallArgument& a = args[i];
            if (!a.value) continue;
            const auto* const id =
                dynamic_cast<const ast::IdentifierExpr*>(a.value.get());
            const bool byLocation = !a.modifier.empty() && a.modifier != "scoped";
            if (byLocation && id && rootOf(ctx_.exprSymbol(*id))) {
                if (a.modifier == "ref") {
                    Value v = readName(*id, st);
                    expose(v, st);
                    v.named = nullptr;
                    out.values.push_back(std::move(v));
                    out.positions.push_back(i);
                }
                out.written.push_back({id, a.modifier == "ref", i});
                continue;
            }
            Value v = eval(a.value.get(), st);
            // The callee may invoke a closure passed here before it returns: "a local
            // that holds it, or a lambda literal written as the argument", at a
            // call-bounded formal (§39.3).
            if (!v.captures.empty() && of && queries_.callBounded(*of, i))
                for (const sema::Symbol* c : v.captures) use(*c, a.value->span.begin, st);
            if (byLocation) displacedByCall(*a.value, st);
            // A move-only value moves into a plain formal too (§15.3).
            if (v.hidden && (!of || isMoveOnly(ctx_.exprType(*a.value)) ||
                             queries_.takesOwnership(*of, i) != 0)) {
                transfer(v, a.value->span.begin, st);
                v.hidden = nullptr;
            }
            hold(*a.value, v, out.values.size(), out, st);
            out.values.push_back(std::move(v));
            out.positions.push_back(i);
        }
        return out;
    }

    // `M(ref h.F)`: the callee may replace the field's value.
    void displacedByCall(const ast::Expr& location, Flow& st) {
        const ast::Expr* const at = peel(&location);
        const auto* const f =
            dynamic_cast<const sema::FieldSymbol*>(ctx_.exprSymbol(*at));
        if (!f || !ownsItsValue(*f, *at)) return;
        const auto [holder, text] = holderOf(*at, st);
        displace(placesOf(holder, *f), holder.named, /*ends=*/false, "", {}, st);
    }

    // The call `of` stored something in each `ref` or `out` location. What the location
    // holds afterwards is decided by the producer's mode and by the location's type:
    //  - the recipient of an `out owned` formal takes an owned value (§22.4), and so
    //    does a `ref` location that named an owned value before the call;
    //  - a plain `out` or a `ref` location "whose type, after substitution, can carry a
    //    borrow" receives "any borrow the call carries ... and the current value of
    //    every such `ref` argument" (§39.1 *A `ref` or plain `out` location outlives
    //    the call*);
    //  - one of a function type is excepted there: "an `out` location carries the
    //    empty set and a `ref` location the set it carried before the call";
    //  - a location of any other type holds no borrow, and has no source.
    // That the local was `null` or unassigned before the call says nothing about the
    // value that the callee stores: only the formal does.
    void writtenByCall(const ast::Expr& of, const Arguments& args, const Sources& from,
                       Flow& st) {
        for (const Arguments::Written& w : args.written) {
            const sema::Symbol& s = *ctx_.exprSymbol(*w.at);
            const Root root = rootOf(&s);
            const sema::TypeRef* const type = ctx_.exprType(*w.at);
            const Local before = localOf(s, st);
            const bool owner = before.state == State::Owned ||
                               before.state == State::Maybe ||
                               before.state == State::Moved;
            if (!owner && w.isRef && isFunction(type)) continue;
            forget(root, st);
            Local& now = st.locals[root];
            now.captures.clear();
            now.sources = {};
            now.state = State::Unset;
            if (owner || queries_.givesOwned(of, w.position)) {
                now.state = State::Owned;
                now.exposed = true;
                continue;
            }
            if (!holdsBorrow(type) || isFunction(type)) continue;
            now.state = State::Borrow;
            // "After the call the location's source set is their union" (§39.1). Where the
            // call carries no borrow, what it stores can only be one of static storage
            // or of nothing, which is a place that the body does not know.
            now.sources = insideOf(from);
            if (now.sources.empty()) now.sources.insert(unknownSource());
            // An `out` location keeps nothing of what it held.
            if (!w.isRef) continue;
            for (const Source& b : before.sources)
                if (b.kind == Source::Kind::Sent) now.sources.insert(b);
        }
    }

    Value call(const ast::Expr& e, const ast::Expr* callee,
               const std::vector<ast::CallArgument>& args, Flow& st) {
        if (dispose(e, callee, args, st)) return {};
        const sema::Symbol* const s = callee ? ctx_.exprSymbol(*callee) : nullptr;
        const auto* const method = dynamic_cast<const sema::MethodSymbol*>(s);
        const bool isStatic = method && hasModifier(*method, "static");
        Value receiver;
        Arguments operands;
        const auto* const id = dynamic_cast<const ast::IdentifierExpr*>(callee);
        if (id && method) {
            if (!isStatic) receiver = thisValue();
        } else if (id && dynamic_cast<const sema::TypeSymbol*>(s)) {
        } else if (callee) {
            const auto* const nc = dynamic_cast<const ast::NullCondMemberExpr*>(callee);
            const auto* const ma = dynamic_cast<const ast::MemberAccessExpr*>(callee);
            const bool ofMethod = !dynamic_cast<const sema::FieldSymbol*>(s) &&
                                  !dynamic_cast<const sema::PropertySymbol*>(s);
            const ast::Expr* const target = nc               ? nc->target.get()
                                            : ma && ofMethod ? ma->target.get()
                                                             : callee;
            invoked_ = peel(target);
            receiver = eval(target, st);
            invoked_ = nullptr;
            hold(*callee, receiver, kReceiver, operands, st);
        }
        Arguments given = arguments(&e, args, st, std::move(operands));
        release(given, &receiver, e.span.begin, st);
        if (dynamic_cast<const sema::ChoiceCaseSymbol*>(s)) {
            Value v;
            for (const Value& a : given.values) {
                const Sources held = insideOf(allOf(a, st));
                v.sources.insert(held.begin(), held.end());
            }
            return v;
        }
        expose(receiver, st);
        for (const Value& a : given.values) expose(a, st);
        unseen(st);
        // What the result may lie inside: the operands that §36.5 names for the callee
        // and its declared return type. A move-only argument counts at any formal
        // (*The sources an argument contributes*, item 3). Where no signature is known,
        // as for a built-in member, it is the receiver; and it is every operand of a
        // static callee, of a function value, and where the receiver has no source.
        const FieldPathQueries::ResultSources by = queries_.resultSources(e);
        Sources all = allOf(receiver, st), from;
        const bool isFunctionValue =
            !method && callee &&
            (rootOf(s) || dynamic_cast<const sema::FieldSymbol*>(s) ||
             dynamic_cast<const sema::PropertySymbol*>(s) ||
             !(id || dynamic_cast<const ast::MemberAccessExpr*>(callee) ||
               dynamic_cast<const ast::NullCondMemberExpr*>(callee)));
        const bool unread = !by.known && (isStatic || isFunctionValue || all.empty());
        if (!by.known || by.receiver) from = all;
        for (std::size_t i = 0; i < given.values.size(); ++i) {
            const Sources of = allOf(given.values[i], st);
            all.insert(of.begin(), of.end());
            const std::size_t at = given.positions[i];
            if (unread || (by.known && at < by.arguments.size() && by.arguments[at]) ||
                (args[at].value && isMoveOnly(ctx_.exprType(*args[at].value))))
                from.insert(of.begin(), of.end());
        }
        writtenByCall(e, given, all, st);
        return result(e, from, st);
    }

    Value lambda(const ast::LambdaExpr& l, Flow& st) {
        Value v;
        auto note = [&](const ast::Expr& e) {
            const auto* const id = dynamic_cast<const ast::IdentifierExpr*>(&e);
            const sema::Symbol* const s = id ? ctx_.exprSymbol(*id) : nullptr;
            if (!rootOf(s)) return;
            const auto* const own = ctx_.lambdaParams(&l);
            if (own && std::find(own->begin(), own->end(), s) != own->end()) return;
            if (s->decl && s->decl->span.begin.offset >= l.span.begin.offset &&
                s->decl->span.begin.offset < l.span.end.offset)
                return;
            v.captures.insert(s);
        };
        auto noStmt = [](const ast::Stmt&) {};
        walkExprDeep(l, note, noStmt);
        // Forming the closure counts for the freeze, as a capture is a holder of the
        // borrow (§39.2 clause 4). It is no use of a borrow that has ended: the closure
        // "reads the variable when it is invoked" (§39.3, §27.5).
        for (const sema::Symbol* s : v.captures)
            use(*s, l.span.begin, st, /*reads=*/false);
        expose(v, st);
        return v;
    }

    // What `e` gives. A value whose type holds no borrow has no source, whatever it was
    // computed from (§3.6); a function value keeps what its producer found: the captures
    // of a lambda, the receiver of a method reference.
    Value eval(const ast::Expr* e, Flow& st) {
        if (!e || !st.reachable) return {};
        Value v = evaluate(e, st);
        if (v.hidden || (v.sources.empty() && v.captures.empty())) return v;
        if (!holdsBorrow(typeOf(*e))) {
            v.sources = {};
            v.captures.clear();
        }
        return v;
    }

    // The type that decides what the value of `e` can hold: for a literal that a
    // location of type `[N]T` is given, that type (see `noteInlineArray`).
    const sema::TypeRef* typeOf(const ast::Expr& e) const {
        const auto noted = inlineArrays_.find(&e);
        return noted != inlineArrays_.end() ? noted->second : ctx_.exprType(e);
    }

    Value evaluate(const ast::Expr* e, Flow& st) {
        if (const auto* id = dynamic_cast<const ast::IdentifierExpr*>(e))
            return readName(*id, st);
        if (const auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(e))
            return readMember(*ma, ctx_.exprSymbol(*e), st);
        if (const auto* nc = dynamic_cast<const ast::NullCondMemberExpr*>(e)) {
            Value v = readMember(*nc, ctx_.exprSymbol(*e), st);
            if (!v.sources.empty()) v.sources.insert(nullSource());
            return v;
        }
        if (dynamic_cast<const ast::NullLiteralExpr*>(e) ||
            dynamic_cast<const ast::DefaultExpr*>(e)) {
            Value v;
            v.sources.insert(nullSource());
            return v;
        }
        if (const auto* bang = dynamic_cast<const ast::PostfixBangExpr*>(e)) {
            Value v = eval(bang->operand.get(), st);
            v.sources.erase(nullSource());
            return v;
        }
        if (const auto* test = dynamic_cast<const ast::TypeTestExpr*>(e)) {
            Value v = eval(test->operand.get(), st);
            if (test->op != "as") return {};
            v.sources.insert(nullSource());
            return v;
        }
        if (const auto* u = dynamic_cast<const ast::UnaryExpr*>(e)) {
            if (u->op == "move" && u->operand) {
                eval(u->replacement.get(), st);
                return moved(*e, *u->operand, st);
            }
            const Value v = eval(u->operand.get(), st);
            const bool runs = u->op == "await" || ctx_.exprSymbol(*e);
            if (!runs) return {};
            expose(v, st);
            unseen(st);
            // A Pattern B `await` takes the task it names (K3.5), an unfrozen kill:
            // the binding owns nothing that a later store could dispose.
            if (u->op == "await" && v.named && isOwned(v.named, st)) leave(v.named, st);
            return result(*e, allOf(v, st), st);
        }
        if (const auto* m = dynamic_cast<const ast::MarkedTransferExpr*>(e)) {
            const sema::Symbol* const s = ctx_.exprSymbol(*e);
            if (!rootOf(s) || localOf(*s, st).state == State::Borrow) return {};
            if (!isMoveOnly(ctx_.exprType(*e)))
                consumed(rootOf(s), std::string(m->name), e->span.begin, st);
            Value v = fresh(*e, isExposed(rootOf(s), st), st);
            handOver(v.hidden, rootOf(s), st);
            v.movedFrom = rootOf(s);
            v.text = std::string(m->name);
            return v;
        }
        if (const auto* c = dynamic_cast<const ast::CallExpr*>(e))
            return call(*e, c->callee.get(), c->args, st);
        if (const auto* c = dynamic_cast<const ast::NullCondCallExpr*>(e))
            return call(*e, c->callee.get(), c->args, st);
        if (const auto* n = dynamic_cast<const ast::NewExpr*>(e)) return made(*n, st);
        if (const auto* ix = dynamic_cast<const ast::IndexExpr*>(e)) {
            Value v = eval(ix->target.get(), st);
            Arguments operands;
            hold(*ix, v, kReceiver, operands, st);
            Arguments given = arguments(nullptr, ix->indices, st, std::move(operands));
            release(given, &v, e->span.begin, st);
            expose(v, st);
            for (const Value& a : given.values) expose(a, st);
            unseen(st);
            return result(*e, allOf(v, st), st);
        }
        if (const auto* b = dynamic_cast<const ast::BinaryExpr*>(e))
            return binary(*b, st);
        if (const auto* c = dynamic_cast<const ast::ConditionalExpr*>(e)) {
            endStatementOf(c->condition.get(), st);
            std::vector<Flow> ends{st, st};
            foundNull(c->condition.get(), true, ends[0]);
            foundNull(c->condition.get(), false, ends[1]);
            std::vector<Value> values;
            values.push_back(eval(c->thenValue.get(), ends[0]));
            values.push_back(eval(c->elseValue.get(), ends[1]));
            return joinArms(*e, ends, values, st);
        }
        if (const auto* c = dynamic_cast<const ast::CaseExpr*>(e)) {
            matched(c->scrutinee.get(), st);
            std::vector<Flow> ends;
            std::vector<Value> values;
            for (const ast::CaseArm& arm : c->arms) {
                Flow at = st;
                eval(arm.guard.get(), at);
                if (arm.bodyKind == ast::CaseArmBodyKind::Block) {
                    block(arm.stmts, at);
                    values.emplace_back();
                    values.back().sources.insert(unknownSource());
                } else {
                    values.push_back(eval(arm.exprBody.get(), at));
                }
                ends.push_back(std::move(at));
            }
            return joinArms(*e, ends, values, st);
        }
        if (const auto* t = dynamic_cast<const ast::ThrowExpr*>(e)) {
            leaveByThrow(t->operand.get(), st);
            return {};
        }
        if (const auto* b = dynamic_cast<const ast::BindExpr*>(e)) {
            scopes_.emplace_back();
            for (const auto& clause : b->clauses) statement(*clause, st);
            Value v = eval(b->body.get(), st);
            closeScope(b->span.end, st);
            v.named = nullptr;
            return v;
        }
        if (const auto* l = dynamic_cast<const ast::LambdaExpr*>(e)) return lambda(*l, st);
        if (const auto* w = dynamic_cast<const ast::WithExpr*>(e)) return copied(*w, st);
        Value v;
        bool runs = false;
        forEachChild(
            *e,
            [&](const ast::Expr& c) {
                Value part = eval(&c, st);
                transfer(part, c.span.begin, st);
                part.hidden = nullptr;
                runs = runs || !isPlainValue(ctx_.exprType(c));
                if (runs) expose(part, st);
                v = join(std::move(v), part);
            },
            [&](const ast::Stmt& s) { statement(s, st); });
        if (runs) unseen(st);
        // A literal typed as `[N]T` is a value that holds what its elements are borrows
        // of, "its one source set" (§15.1.2), and no owner of them.
        const sema::TypeRef* const t = ctx_.exprType(*e);
        const bool holdsItsElements =
            inlineArrays_.count(e) != 0 ||
            (t && t->kind == sema::TypeRef::Kind::InlineArray && !t->arrayOwned);
        if (!holdsItsElements && common::producesFreshOwnedValue(*e, ctx_))
            return fresh(*e, runs, st);
        v.sources = insideOf(v.sources);
        if (v.sources.empty()) v.sources.insert(unknownSource());
        return v;
    }

    // `r with (F := e)` is "a copy with the named fields replaced" (§9.5), built from
    // the storage of `r` by no code of the record's. The copy holds what `r` holds
    // where a component that is not replaced may hold a borrow, and what each new
    // value holds.
    Value copied(const ast::WithExpr& w, Flow& st) {
        Value v = eval(w.source.get(), st);
        transfer(v, w.source->span.begin, st);
        v.hidden = nullptr;
        v.named = nullptr;
        // §9.5 (v0.388): "The set of the source expression is left out only where the
        // new values replace every field that can carry a borrow".
        if (!queries_.withKeeps(w)) {
            v.sources = {};
            v.captures.clear();
        }
        for (const ast::WithExpr::InitAssign& a : w.assigns) {
            Value part = eval(a.value.get(), st);
            transfer(part, a.value->span.begin, st);
            part.hidden = nullptr;
            v = join(std::move(v), part);
        }
        v.sources = insideOf(v.sources);
        if (v.sources.empty()) v.sources.insert(unknownSource());
        return v;
    }

    static Source nullSource() {
        Source s;
        s.kind = Source::Kind::Null;
        return s;
    }

    Value made(const ast::NewExpr& n, Flow& st) {
        Arguments given = arguments(&n, n.args, st);
        release(given, nullptr, n.span.begin, st);
        // The constructor may have kept any reference it was given.
        bool holds = false;
        Value v;
        for (const Value& a : given.values) {
            const Sources of = allOf(a, st);
            v.sources.insert(of.begin(), of.end());
            expose(a, st);
        }
        for (const ast::CallArgument& a : n.args)
            holds = holds || !a.value || !isPlainValue(ctx_.exprType(*a.value));
        const Sources all = v.sources;
        unseen(st);
        writtenByCall(n, given, all, st);
        if (common::producesFreshOwnedValue(n, ctx_)) return fresh(n, holds, st);
        // A record built from its positional fields is a borrow-bearing value that
        // holds each borrow as it was given, path and all (§39.2 *Field paths*
        // clause 4), so it is a holder for §39.3 *Use after a certain end*. What a
        // declared constructor keeps may be anything inside what it was given.
        if (!queries_.holdsItsArguments(n)) v.sources = insideOf(v.sources);
        return v;
    }

    Value binary(const ast::BinaryExpr& b, Flow& st) {
        if (b.op == "??" || b.op == "and" || b.op == "or") {
            Value left = eval(b.left.get(), st);
            left.sources.erase(nullSource());
            std::vector<Flow> ends{st, st};
            if (left.hidden) ends[1].locals.erase(left.hidden);
            if (b.op != "??") foundNull(b.left.get(), b.op == "and", ends[1]);
            std::vector<Value> values{left, eval(b.right.get(), ends[1])};
            Value v = joinArms(b, ends, values, st);
            return b.op == "??" ? v : Value{};
        }
        const Value left = eval(b.left.get(), st);
        const Value right = eval(b.right.get(), st);
        if (!ctx_.exprSymbol(b)) return {};  // no user-defined operator
        expose(left, st);
        expose(right, st);
        unseen(st);
        Sources from = allOf(left, st);
        const Sources more = allOf(right, st);
        from.insert(more.begin(), more.end());
        return result(b, from, st);
    }

    // What a pattern takes out of an owned value is not followed.
    void matched(const ast::Expr* scrutinee, Flow& st) {
        const Value v = eval(scrutinee, st);
        if (v.hidden) leave(v.hidden, st);
    }

    // ---- statements --------------------------------------------------------

    struct Declared {
        Root root;
        std::string name;
        const sema::TypeRef* type;
    };
    // What the walk is inside. Each records how much of the other stacks lay around it
    // where it began, which is what the text around it can name.
    struct Loop {
        std::string_view label;
        std::size_t depth;  // of the scopes around it
        std::size_t tries;  // of the `try` statements around it
        Flow breaks, continues;
    };
    struct Try {  // one whose body or handler is being walked
        const ast::TryStmt* statement;
        std::size_t depth;  // of the scopes around it
        std::size_t loops;  // of the loops around it
        bool inBody;        // an exception reaches its handlers
        Flow thrown;        // where an exception may leave the body
        Flow raised;        // where one may leave the statement, before its `finally`
    };

    void leaveScope(const std::vector<Declared>& scope, SourceLocation loc, Flow& st) {
        for (auto d = scope.rbegin(); d != scope.rend() && st.reachable; ++d) {
            const auto at = st.locals.find(d->root);
            if (at == st.locals.end()) continue;
            if (at->second.state == State::Owned || at->second.state == State::Maybe) {
                endOwned(d->root, endsCertainly(d->type, /*explicitCall=*/false),
                         "the end of the scope of `" + d->name + "`", loc, st);
                forget(d->root, st);
                st.locals.erase(d->root);
                if (!isPlainValue(d->type)) unseen(st);
            } else {
                forget(d->root, st);
                st.locals.erase(d->root);
            }
        }
    }

    void closeScope(SourceLocation loc, Flow& st) {
        const std::vector<Declared> scope = std::move(scopes_.back());
        scopes_.pop_back();
        leaveScope(scope, loc, st);
    }

    // The scopes a jump leaves, from the one at `from` to the one at `depth`.
    void leaveScopes(std::size_t from, std::size_t depth, SourceLocation loc, Flow& st) {
        for (std::size_t i = from; i > depth; --i)
            leaveScope(scopes_[i - 1], loc, st);
    }

    void block(const StmtList& body, Flow& st) {
        scopes_.emplace_back();
        for (const auto& s : body)
            if (s && st.reachable) statement(*s, st);
        const SourceLocation end =
            body.empty() || !body.back() ? SourceLocation{} : body.back()->span.end;
        closeScope(end, st);
    }

    // What a statement's expressions minted and nobody took ends with it (K8).
    void endTemporaries(std::size_t mark, SourceLocation loc, Flow& st) {
        while (hidden_.size() > mark) {
            const auto [root, type] = hidden_.back();
            hidden_.pop_back();
            const auto at = st.locals.find(root);
            if (at == st.locals.end()) continue;
            if (at->second.state == State::Owned) {
                endOwned(root, endsCertainly(type, /*explicitCall=*/false),
                         "the end of the statement that moved it", loc, st);
                forget(root, st);
                st.locals.erase(root);
                unseen(st);
            } else {
                forget(root, st);
                st.locals.erase(root);
            }
        }
    }

    // A condition is a full expression of its own.
    void endStatementOf(const ast::Expr* e, Flow& st) {
        const std::size_t mark = hidden_.size();
        eval(e, st);
        if (e) endTemporaries(mark, e->span.end, st);
    }

    // A loop inside a loop is walked again in every round of the outer one, and a
    // `finally` part once for each way out, so the walks of a body can double with each
    // level of nesting. Above this bound the body is given up: nothing is known of it,
    // and nothing of it is refused (`run`).
    bool withinBudget(const ast::Stmt& s, const Flow& st) {
        constexpr std::size_t kAgain = 200'000, kTimes = 16;
        const std::size_t cost = st.locals.size() + 1;
        if (walked_.insert(&s).second)
            first_ += cost;
        else
            again_ += cost;
        if (again_ > kAgain + kTimes * first_) gaveUp_ = true;
        return !gaveUp_;
    }

    void statement(const ast::Stmt& s, Flow& st) {
        if (gaveUp_ || !withinBudget(s, st)) return;
        noteThrowPoint(st);
        const std::size_t mark = hidden_.size();
        execute(s, st);
        endTemporaries(mark, s.span.end.line ? s.span.end : s.span.begin, st);
        // The consumer of an iterator may stop at a `yield`; any other statement may
        // have raised after all it did.
        const auto* const y = dynamic_cast<const ast::YieldStmt*>(&s);
        if (y && !y->isBreak)
            noteAbandonPoint(st);
        else
            noteThrowPoint(st);
    }

    void declare(const ast::Node& decl, std::string_view name, const ast::Expr* init,
                 bool marker, const ast::Type* written, bool pins, Flow& st) {
        const Root root = &decl;
        const sema::TypeRef* type = written ? ctx_.resolvedType(*written) : nullptr;
        if (!type && init) type = ctx_.exprType(*init);
        noteInlineArray(init, type);
        Value v = valueOf(init, marker, st);
        if (!v.hidden && type && !holdsBorrow(type)) {
            v.sources = {};
            v.captures.clear();
        }
        forget(root, st);
        st.locals[root] = Local{};
        bind(root, v, st);
        if (pins && st.locals[root].state == State::Borrow)
            pins_.emplace(root, std::string(name));
        scopes_.back().push_back({root, std::string(name), type});
    }

    // A literal that a local of type `[N]T` is given, written or as a branch of the
    // value: the literal has no type of its own, the local says what it is.
    void noteInlineArray(const ast::Expr* e, const sema::TypeRef* target) {
        if (!e || !target || target->kind != sema::TypeRef::Kind::InlineArray ||
            target->arrayOwned)
            return;
        if (const auto* c = dynamic_cast<const ast::ConditionalExpr*>(e)) {
            inlineArrays_[c] = target;
            noteInlineArray(c->thenValue.get(), target);
            noteInlineArray(c->elseValue.get(), target);
        } else if (const auto* l = dynamic_cast<const ast::CollectionLiteralExpr*>(e)) {
            inlineArrays_[l] = target;
            for (const auto& element : l->elements)
                noteInlineArray(element.get(), target->arrayElement);
        }
    }

    // The value of an initializer or a right-hand side. The transfer marker may stand
    // outside the expression.
    Value valueOf(const ast::Expr* e, bool marker, Flow& st) {
        const auto* const u = dynamic_cast<const ast::UnaryExpr*>(peel(e));
        if (e && marker && !(u && u->op == "move")) return moved(*e, *e, st);
        return eval(e, st);
    }

    // The local `root`, which holds nothing now, gets `v`.
    static void bind(Root root, const Value& v, Flow& st) {
        Local& l = st.locals[root];
        if (v.hidden) {
            handOver(root, v.hidden, st);
            st.locals.erase(v.hidden);
            return;
        }
        l.captures = v.captures;
        if (v.sources.empty()) {
            if (!v.captures.empty()) l.state = State::Borrow;
            return;
        }
        const bool onlyNull =
            std::all_of(v.sources.begin(), v.sources.end(), [](const Source& s) {
                return s.kind == Source::Kind::Null;
            });
        l.state = onlyNull ? State::Unset : State::Borrow;
        for (Source s : v.sources) {
            if (s.kind == Source::Kind::Live && s.root == root) s = unknownSource();
            l.sources.insert(std::move(s));
        }
        limit(l);
        if (v.named) {
            const auto from = st.locals.find(v.named);
            if (from != st.locals.end() && from->second.state == State::Borrow) {
                l.stale = from->second.stale;
                st.pairs.insert(root, st.pairs.ownedOf(v.named));
            }
        }
    }

    void assignLocal(const sema::Symbol& target, const ast::AssignmentStmt& as,
                     Flow& st) {
        noteInlineArray(as.value.get(), ctx_.exprType(*as.target));
        const Value v = valueOf(as.value.get(), as.valueHasOwnedMarker, st);
        if (!st.reachable) return;
        const Root root = rootOf(&target);
        Local& l = localOf(target, st);
        if (as.op != ":=" && !(as.op == "??=")) {
            if (!isPlainValue(ctx_.exprType(*as.target))) unseen(st);
            return;
        }
        const Local before = l;
        if (as.op == "??=") {  // displaces nothing
            Flow kept = st;
            if (v.hidden) kept.locals.erase(v.hidden);
            st.locals[root] = Local{};
            bind(root, v, st);
            joinInto(st, kept);
            return;
        }
        put(root, target, as, v, before, st);
    }

    void put(Root root, const sema::Symbol& target, const ast::AssignmentStmt& as,
             const Value& v, const Local& before, Flow& st) {
        const bool owned = before.state == State::Owned || before.state == State::Maybe;
        if (owned) {
            if (!isMoveOnly(ctx_.exprType(*as.target)))
                consumed(root, std::string(target.name), as.span.begin, st);
            send(root, root, std::string(target.name), as.span.begin, st);
            endOwned(root, /*ends=*/false, "", as.span.begin, st);
        }
        forget(root, st);
        st.locals[root] = Local{};
        bind(root, v, st);
        // An owned variable that takes `null` stays one.
        if (owned && st.locals[root].state == State::Unset)
            st.locals[root].state = State::Moved;
        if (owned) unseen(st);
    }

    void assign(const ast::AssignmentStmt& as, Flow& st) {
        const ast::Expr* const target = as.target.get();
        const ast::Expr* const at = peel(target);
        if (!at) {
            eval(as.value.get(), st);
            return;
        }
        const sema::Symbol* const s = ctx_.exprSymbol(*at);
        if (dynamic_cast<const ast::IdentifierExpr*>(at) && rootOf(s)) {
            assignLocal(*s, as, st);
            return;
        }
        const auto* const f = dynamic_cast<const sema::FieldSymbol*>(s);
        if (f && ownsItsValue(*f, *at) && (as.op == ":=" || as.op == "??=")) {
            storeInField(as, *at, *f, st);
            return;
        }
        // A plain field, an accessor, a slot, static storage.
        bool takes = false;
        bool lent = false;  // a place that is known to take no ownership
        Value holder;
        if (f && !hasModifier(*f, "static")) {
            holder = holderOf(*at, st).first;
            lent = true;
        } else if (const auto* p = dynamic_cast<const sema::PropertySymbol*>(s)) {
            holder = holderOf(*at, st).first;
            takes = p->setterTakesOwned;
            lent = !takes;
        } else if (const auto* ix = dynamic_cast<const ast::IndexExpr*>(at)) {
            holder = eval(ix->target.get(), st);
            Arguments indices = arguments(nullptr, ix->indices, st);
            release(indices, nullptr, ix->span.begin, st);
            const sema::TypeRef* const t = ctx_.exprType(*ix->target);
            const auto* const indexer = dynamic_cast<const sema::PropertySymbol*>(s);
            takes = (indexer && indexer->setterTakesOwned) ||
                    (t && ((t->kind == sema::TypeRef::Kind::InlineArray && t->arrayOwned) ||
                           (t->kind == sema::TypeRef::Kind::Named && !t->declaration &&
                            t->headName().starts_with("Owning"))));
        } else if (f) {
            takes = hasModifier(*f, "owned");
            lent = !takes;
        }
        const Value v = consumedOr(as.value.get(), as.valueHasOwnedMarker, takes, st);
        if (!st.reachable) return;
        if (!lent) transfer(v, as.value->span.begin, st);
        const bool intoUnexposed =
            f && !holder.sources.empty() &&
            std::all_of(holder.sources.begin(), holder.sources.end(),
                        [&](const Source& h) {
                            return h.kind == Source::Kind::Live && isOwned(h.root, st) &&
                                   !isExposed(h.root, st);
                        });
        Value kept = v;
        kept.hidden = nullptr;
        if (!intoUnexposed) expose(kept, st);
        if (!f) {
            expose(holder, st);
            unseen(st);
        } else if (!isPlainValue(ctx_.exprType(*at)) && as.op != ":=") {
            unseen(st);
        }
    }

    // The right-hand side of a store that takes ownership where `takes`: a named owned
    // local needs no marker there.
    Value consumedOr(const ast::Expr* e, bool marker, bool takes, Flow& st) {
        const ast::Expr* const named = peel(e);
        const sema::Symbol* const s =
            dynamic_cast<const ast::IdentifierExpr*>(named) ? ctx_.exprSymbol(*named)
                                                            : nullptr;
        if (takes && rootOf(s) && localOf(*s, st).state != State::Borrow &&
            localOf(*s, st).state != State::Unset)
            return moved(*e, *e, st);
        return valueOf(e, marker, st);
    }

    void storeInField(const ast::AssignmentStmt& as, const ast::Expr& at,
                      const sema::FieldSymbol& f, Flow& st) {
        const auto [holder, text] = holderOf(at, st);
        const Sources places = placesOf(holder, f);
        // Clause 6: the window closes where the right-hand side begins.
        const auto hold = [&](bool on) {
            eachBorrow(st, [&](Root, Local& l) {
                Sources out;
                for (Source s : l.sources) {
                    s.held = on && s.kind == Source::Kind::Live && s.sure;
                    out.insert(std::move(s));
                }
                l.sources = std::move(out);
            });
        };
        hold(true);
        const Value v =
            consumedOr(as.value.get(), as.valueHasOwnedMarker, /*takes=*/true, st);
        if (!st.reachable) return;
        Flow kept = st;
        // Another domain may reach static storage: the store is a transfer there.
        const bool isShared =
            std::any_of(places.begin(), places.end(),
                        [&](const Source& p) { return dynamicStorage(p.root); });
        if (isShared) transfer(v, as.value->span.begin, st);
        if (as.op == ":=")
            displace(places, holder.named,
                     endsCertainly(ctx_.exprType(at), /*explicitCall=*/false),
                     "the write to `" + text + "`", as.span.begin, st);
        hold(false);
        if (v.hidden && !isShared) {
            Sources around;
            for (const Source& s : holder.sources)
                if (s.inside && (s.kind == Source::Kind::Live ||
                                 s.kind == Source::Kind::Unknown))
                    around.insert(s);
            stored(places, around, holder.named, v.hidden, st);
            st.locals.erase(v.hidden);
        }
        if (as.op == ":=") {
            unseen(st);  // the displaced value's destructor
            return;
        }
        if (v.hidden) kept.locals.erase(v.hidden);
        joinInto(st, kept);
        hold(false);
    }

    // ---- control flow ------------------------------------------------------

    // On the path where `condition` is `holds`, an owned variable it finds to be `null`
    // holds no value: no borrow is of one, and an overwrite displaces none (K3.11). A
    // borrow that had the variable as a source has an unknown one in its place
    // (`forget`), so that the sources it has from other paths are not all that it has
    // (§39.3 *Use after a certain end*: "every source the borrow has on every path to
    // the use").
    //
    // A borrow that the test finds to be `null` "refers to no value and has no source",
    // and that "lasts until the local is assigned again" (§39.3, as #11646 ruled it):
    // on that path it has the null source only, and no write ends it.
    void foundNull(const ast::Expr* condition, bool holds, Flow& st) {
        const auto* const e = condition;
        if (const auto* u = dynamic_cast<const ast::UnaryExpr*>(e); u && u->op == "not")
            return foundNull(u->operand.get(), !holds, st);
        const auto* const b = dynamic_cast<const ast::BinaryExpr*>(e);
        if (!b) return;
        if (b->op == (holds ? "and" : "or")) {
            foundNull(b->left.get(), holds, st);
            foundNull(b->right.get(), holds, st);
            return;
        }
        if (b->op == "and" || b->op == "or") {
            // One operand decided: the left one, or the right one after it.
            Flow other = st;
            foundNull(b->left.get(), holds, st);
            foundNull(b->left.get(), !holds, other);
            foundNull(b->right.get(), holds, other);
            joinInto(st, other);
            return;
        }
        if (b->op != (holds ? "=" : "<>") || ctx_.exprSymbol(*b)) return;
        const bool nullLeft = dynamic_cast<const ast::NullLiteralExpr*>(b->left.get());
        if (!nullLeft && !dynamic_cast<const ast::NullLiteralExpr*>(b->right.get())) return;
        const ast::Expr* const of = peel((nullLeft ? b->right : b->left).get());
        const Root root = dynamic_cast<const ast::IdentifierExpr*>(of)
                              ? rootOf(ctx_.exprSymbol(*of))
                              : nullptr;
        if (!root) return;
        if (isOwned(root, st)) {
            leave(root, st);
            return;
        }
        const auto at = st.locals.find(root);
        if (at == st.locals.end() || at->second.state != State::Borrow ||
            unstable_.count(root))
            return;
        at->second.sources = {nullSource()};
        at->second.captures.clear();
    }

    // Where an exception may be raised: it reaches the handlers of the innermost `try`
    // whose body the walk is in, or leaves the one whose handler it is in.
    void noteThrowPoint(const Flow& st) {
        if (tries_.empty()) return;
        Try& around = tries_.back();
        joinInto(around.inBody ? around.thrown : around.raised, st);
    }

    // Where an iterator body may be left for good at a `yield`: the `finally` parts
    // run, the handlers do not.
    void noteAbandonPoint(const Flow& st) {
        if (!tries_.empty()) joinInto(tries_.back().raised, st);
    }

    void leaveByThrow(const ast::Expr* operand, Flow& st) {
        const ast::Expr* const named = peel(operand);
        const sema::Symbol* const s =
            named ? ctx_.exprSymbol(*named) : nullptr;
        eval(operand, st);
        if (dynamic_cast<const ast::IdentifierExpr*>(named) && rootOf(s) &&
            isOwned(rootOf(s), st))
            leave(rootOf(s), st);
        noteThrowPoint(st);
        st.reachable = false;
    }

    template <class Body>
    void loop(std::string_view label, Flow& st, Body&& iteration) {
        const Flow entry = st;
        Flow head = entry;
        constexpr int kRounds = 40;
        for (int round = 0;; ++round) {
            const std::size_t frozen = frozen_.size(), dead = dead_.size();
            Loop frame{label, scopes_.size(), tries_.size(), {}, {}};
            frame.breaks.reachable = frame.continues.reachable = false;
            loops_.push_back(std::move(frame));
            Flow back = head, exit;
            // A name the pass did not see declared may be one per iteration.
            for (Root root : loose_) forget(root, back);
            iteration(back, exit);
            const Loop done = std::move(loops_.back());
            loops_.pop_back();
            Flow next = head;
            joinInto(next, back);
            joinInto(next, done.continues);
            if (next == head || round == kRounds || gaveUp_) {
                joinInto(exit, done.breaks);
                st = std::move(exit);
                if (round == kRounds) {  // did not settle: nothing is known
                    frozen_.resize(frozen);
                    dead_.resize(dead);
                    st.locals.clear();
                    st.pairs.clear();
                }
                return;
            }
            frozen_.resize(frozen);
            dead_.resize(dead);
            head = std::move(next);
        }
    }

    template <class T>
    static std::vector<T> cutOff(std::vector<T>& from, std::size_t keep) {
        std::vector<T> tail(std::make_move_iterator(from.begin() +
                                                    static_cast<std::ptrdiff_t>(keep)),
                            std::make_move_iterator(from.end()));
        from.erase(from.begin() + static_cast<std::ptrdiff_t>(keep), from.end());
        return tail;
    }
    template <class T>
    static void putBack(std::vector<T>& onto, std::vector<T>& tail) {
        for (T& t : tail) onto.push_back(std::move(t));
    }

    // Control leaves for a place that has `tries` `try` statements and `depth` scopes
    // around it. The scopes it leaves end, and the `finally` parts on the way run, the
    // inner ones first. Each runs with what its own `try` statement has around it, and
    // with nothing else on the stacks, so that a jump, a loop or a throw inside it
    // resolves as the text says; what was taken off is put back after. `st` is where
    // control arrives, and is unreachable if a `finally` part left another way.
    //
    // What the `finally` parts use is not reported from here. Each is also walked at its
    // own `try` statement from the join of the points an exception may leave it at, and
    // those include the point before this jump; a use is an error of §39.3 only where
    // the value has ended on every path.
    void unwind(std::size_t tries, std::size_t depth, SourceLocation loc, Flow& st) {
        const std::size_t frozen = frozen_.size(), dead = dead_.size();
        struct Removed {
            std::vector<Try> tries;
            std::vector<Loop> loops;
            std::vector<std::vector<Declared>> scopes;
        };
        std::vector<Removed> removed;
        while (tries_.size() > tries && st.reachable) {
            const ast::TryStmt* const leaving = tries_.back().statement;
            const std::size_t around = tries_.back().depth;
            const std::size_t loops = tries_.back().loops;
            leaveScopes(scopes_.size(), around, loc, st);
            Removed r;
            r.tries = cutOff(tries_, tries_.size() - 1);
            r.loops = cutOff(loops_, std::min(loops, loops_.size()));
            r.scopes = cutOff(scopes_, std::min(around, scopes_.size()));
            removed.push_back(std::move(r));
            if (leaving->hasFinally && st.reachable) block(leaving->finallyBody, st);
        }
        if (st.reachable) leaveScopes(scopes_.size(), depth, loc, st);
        for (auto r = removed.rbegin(); r != removed.rend(); ++r) {
            putBack(tries_, r->tries);
            putBack(loops_, r->loops);
            putBack(scopes_, r->scopes);
        }
        frozen_.resize(frozen);
        dead_.resize(dead);
    }

    void jump(std::string_view label, bool isBreak, SourceLocation loc, Flow& st) {
        std::size_t target = loops_.size();
        for (std::size_t i = loops_.size(); i-- > 0;)
            if (label.empty() || loops_[i].label == label) {
                target = i;
                break;
            }
        if (target < loops_.size()) {
            unwind(loops_[target].tries, loops_[target].depth, loc, st);
            // `unwind` put the stacks back as they were: the index holds.
            Loop& to = loops_[target];
            joinInto(isBreak ? to.breaks : to.continues, st);
        }
        st.reachable = false;
    }

    // `return value;`. The value is computed, which may raise; then the `finally` parts
    // around the statement run. That the value leaves the body is not a transfer that a
    // later use could follow: nothing of the body runs after it but those parts, and they
    // run while the caller's slot holds the value.
    void returned(const ast::Expr* value, SourceLocation loc, Flow& st) {
        const Value v = eval(value, st);
        if (!st.reachable) return;
        noteThrowPoint(st);
        // The caller has the value now: no scope that the `return` leaves ends it.
        if (v.hidden) {
            leave(v.hidden, st);
            st.locals.erase(v.hidden);
        } else if (v.named && isOwned(v.named, st)) {
            leave(v.named, st);
        }
        unwind(0, 0, loc, st);
        st.reachable = false;
    }

    void tryStatement(const ast::TryStmt& tr, Flow& st) {
        Try frame{&tr, scopes_.size(), loops_.size(), /*inBody=*/true, {}, {}};
        frame.thrown.reachable = frame.raised.reachable = false;
        tries_.push_back(std::move(frame));
        const std::size_t self = tries_.size() - 1;
        Flow normal = st;
        noteThrowPoint(st);
        block(tr.body, normal);
        // The walk put `tries_` back as it was; it may have moved the frame meanwhile.
        Flow thrown = std::move(tries_[self].thrown);
        tries_[self].inBody = false;
        dropInner(thrown, st);
        // An exception that no handler takes leaves the statement as it is.
        joinInto(tries_[self].raised, thrown);
        for (const ast::CatchArm& arm : tr.catches) {
            Flow at = thrown;
            scopes_.emplace_back();
            eval(arm.guard.get(), at);
            if (arm.body) statement(*arm.body, at);
            closeScope(arm.body ? arm.body->span.end : SourceLocation{}, at);
            joinInto(normal, at);
        }
        Flow raised = std::move(tries_[self].raised);
        tries_.pop_back();
        dropInner(raised, st);
        if (tr.hasFinally) {
            // On the exceptional paths, and on the normal one. The uses are reported
            // from the first walk, whose state is the join of every point an exception
            // may leave the statement at, the end of its body and handlers among them.
            const bool exceptional = raised.reachable;
            if (exceptional) block(tr.finallyBody, raised);
            const std::size_t frozen = frozen_.size(), dead = dead_.size();
            block(tr.finallyBody, normal);
            if (exceptional) {
                frozen_.resize(frozen);
                dead_.resize(dead);
            }
        }
        noteThrowPoint(raised);
        st = std::move(normal);
    }

    // The unwind left the scopes the body of the `try` opened.
    static void dropInner(Flow& at, const Flow& around) {
        if (!at.reachable) return;
        std::vector<Root> inner;
        for (const auto& [root, l] : at.locals)
            if (!around.locals.count(root)) inner.push_back(root);
        for (Root root : inner) {
            forget(root, at);
            at.locals.erase(root);
        }
    }

    void execute(const ast::Stmt& s, Flow& st) {
        if (const auto* d = dynamic_cast<const ast::LocalDecl*>(&s)) {
            declare(*d, d->name, d->initializer.get(), d->initializerHasOwnedMarker,
                    d->type.get(), d->isUsing, st);
        } else if (const auto* c = dynamic_cast<const ast::LocalConstDecl*>(&s)) {
            declare(*c, c->name, c->value.get(), false, c->type.get(), false, st);
        } else if (const auto* x = dynamic_cast<const ast::ExpressionStmt*>(&s)) {
            eval(x->expr.get(), st);
        } else if (const auto* as = dynamic_cast<const ast::AssignmentStmt*>(&s)) {
            assign(*as, st);
        } else if (const auto* inc = dynamic_cast<const ast::IncrementStmt*>(&s)) {
            eval(inc->target.get(), st);
            if (dynamic_cast<const sema::PropertySymbol*>(ctx_.exprSymbol(*inc->target)))
                unseen(st);
        } else if (const auto* d = dynamic_cast<const ast::DiscardStmt*>(&s)) {
            discard(*d, st);
        } else if (const auto* r = dynamic_cast<const ast::ReturnStmt*>(&s)) {
            returned(r->value.get(), s.span.begin, st);
        } else if (const auto* t = dynamic_cast<const ast::ThrowStmt*>(&s)) {
            leaveByThrow(t->value.get(), st);
        } else if (const auto* y = dynamic_cast<const ast::YieldStmt*>(&s)) {
            if (y->isBreak) {
                returned(y->value.get(), s.span.begin, st);
                return;
            }
            const Value v = eval(y->value.get(), st);
            transfer(v, s.span.begin, st);
            expose(v, st);
            unseen(st);
        } else if (const auto* b = dynamic_cast<const ast::BreakStmt*>(&s)) {
            jump(b->label, /*isBreak=*/true, s.span.begin, st);
        } else if (const auto* c = dynamic_cast<const ast::ContinueStmt*>(&s)) {
            jump(c->label, /*isBreak=*/false, s.span.begin, st);
        } else if (const auto* i = dynamic_cast<const ast::IfStmt*>(&s)) {
            Flow out;
            out.reachable = false;
            const auto arm = [&](const ast::Expr* condition, const StmtList& body) {
                endStatementOf(condition, st);
                Flow at = st;
                foundNull(condition, true, at);
                foundNull(condition, false, st);
                block(body, at);
                joinInto(out, at);
            };
            arm(i->ifBranch.condition.get(), i->ifBranch.body);
            for (const auto& el : i->elifBranches) arm(el.condition.get(), el.body);
            if (i->hasElse) block(i->elseBody, st);
            joinInto(out, st);
            st = std::move(out);
        } else if (const auto* w = dynamic_cast<const ast::WhileStmt*>(&s)) {
            loop(w->label, st, [&](Flow& cur, Flow& exit) {
                endStatementOf(w->condition.get(), cur);
                exit = cur;
                // §21.3: a `while true` loop has no condition-false exit.
                const auto* const always =
                    dynamic_cast<const ast::BoolLiteralExpr*>(w->condition.get());
                exit.reachable = !(always && always->value);
                foundNull(w->condition.get(), false, exit);
                foundNull(w->condition.get(), true, cur);
                block(w->body, cur);
            });
        } else if (const auto* f = dynamic_cast<const ast::ForStmt*>(&s)) {
            Value over = eval(f->iterable.get(), st);
            eval(f->withExpr.get(), st);
            expose(over, st);
            unseen(st);
            loop(f->label, st, [&](Flow& cur, Flow& exit) {
                unseen(cur);
                exit = cur;
                block(f->body, cur);
                unseen(cur);
            });
        } else if (const auto* d = dynamic_cast<const ast::DoEndBlock*>(&s)) {
            block(d->body, st);
        } else if (const auto* t = dynamic_cast<const ast::TryStmt*>(&s)) {
            tryStatement(*t, st);
        } else if (const auto* c = dynamic_cast<const ast::CaseStmt*>(&s)) {
            matched(c->scrutinee.get(), st);
            Flow out;
            out.reachable = false;
            for (const ast::CaseArm& arm : c->arms) {
                Flow at = st;
                eval(arm.guard.get(), at);
                if (arm.bodyKind == ast::CaseArmBodyKind::Block)
                    block(arm.stmts, at);
                else
                    eval(arm.exprBody.get(), at);
                joinInto(out, at);
            }
            if (!c->noMatchEdgeStaticallyDead) joinInto(out, st);
            st = std::move(out);
        }
    }

    void discard(const ast::DiscardStmt& d, Flow& st) {
        const ast::Expr* const of = peel(d.value.get());
        const sema::Symbol* const s =
            dynamic_cast<const ast::IdentifierExpr*>(of) ? ctx_.exprSymbol(*of) : nullptr;
        if (!rootOf(s) || localOf(*s, st).state == State::Borrow) {
            eval(d.value.get(), st);
            unseen(st);
            return;
        }
        endOwned(rootOf(s), endsCertainly(ctx_.exprType(*of), /*explicitCall=*/false),
                 "the discard of `" + std::string(s->name) + "`", d.span.begin, st);
        unseen(st);
    }

    sema::SemaContext& ctx_;
    const FieldPathQueries& queries_;
    bool allowParamRoots_;
    const ast::LambdaExpr* lambda_;
    std::unordered_set<Root> unstable_;  // no stable local (§7.4)
    std::unordered_set<Root> statics_;
    std::set<Root> loose_;  // names bound by a form this pass does not follow
    std::unordered_map<Root, std::string> pins_;  // the `using var` borrows, by name
    std::vector<std::vector<Declared>> scopes_;
    std::vector<std::pair<Root, const sema::TypeRef*>> hidden_;
    // Indexed, never iterated, across a walk: a walk pushes on them, and `unwind`
    // takes their tails off and puts them back.
    std::vector<Loop> loops_;
    std::unordered_set<const ast::Stmt*> walked_;
    std::size_t first_ = 0, again_ = 0;  // what the walks cost (`withinBudget`)
    bool gaveUp_ = false;
    std::vector<Try> tries_;
    std::vector<Frozen> frozen_;
    std::vector<Dead> dead_;
    const ast::Expr* invoked_ = nullptr;  // the function value that a call is invoking
    // A literal, and the type of the location it is given to: see `noteInlineArray`.
    std::unordered_map<const ast::Expr*, const sema::TypeRef*> inlineArrays_;
};

// What one body is: the statements of a block, or one expression.
struct Body {
    const StmtList* statements = nullptr;
    const ast::Expr* expression = nullptr;

    template <class OnExpr, class OnStmt>
    void walk(OnExpr&& onExpr, OnStmt&& onStmt) const {
        if (statements)
            for (const auto& s : *statements)
                if (s) walkStmtDeep(*s, onExpr, onStmt);
        if (expression) walkExprDeep(*expression, onExpr, onStmt);
    }
};

// The variables that the lambdas in `body` assign, and those lambdas. With `everywhere`,
// the variables any statement assigns.
std::unordered_set<Root> assignedIn(const Body& body, sema::SemaContext& ctx,
                                    bool everywhere,
                                    std::vector<const ast::LambdaExpr*>& lambdas) {
    std::unordered_set<Root> out;
    const auto note = [&](const ast::Expr* e) {
        if (!dynamic_cast<const ast::IdentifierExpr*>(e)) return;
        const sema::Symbol* const s = ctx.exprSymbol(*e);
        if (dynamic_cast<const sema::LocalSymbol*>(s))
            out.insert(s->decl ? static_cast<Root>(s->decl) : s);
        else if (s)
            out.insert(s);
    };
    auto inExpr = [&](const ast::Expr& e) {
        const auto of = [&](const std::vector<ast::CallArgument>& args) {
            for (const ast::CallArgument& a : args)
                if (!a.modifier.empty() && a.modifier != "scoped") note(a.value.get());
        };
        if (const auto* c = dynamic_cast<const ast::CallExpr*>(&e)) of(c->args);
        if (const auto* c = dynamic_cast<const ast::NullCondCallExpr*>(&e)) of(c->args);
        if (const auto* n = dynamic_cast<const ast::NewExpr*>(&e)) of(n->args);
    };
    auto inStmt = [&](const ast::Stmt& s) {
        if (const auto* as = dynamic_cast<const ast::AssignmentStmt*>(&s))
            note(as->target.get());
    };
    auto noStmt = [](const ast::Stmt&) {};
    auto onLambda = [&](const ast::Expr& e) {
        const auto* const l = dynamic_cast<const ast::LambdaExpr*>(&e);
        if (!l) return;
        lambdas.push_back(l);
        if (!everywhere) walkExprDeep(e, inExpr, inStmt);
    };
    if (everywhere) body.walk(inExpr, inStmt);
    body.walk(onLambda, noStmt);
    return out;
}

// What the pass needs to know of a body before it walks it.
struct Survey {
    bool namesOwnedField = false;  // without one the body has no field path
    // Without a transfer or an overwrite of a local that can own a value, the body has
    // no consume that a borrow of a whole binding could be live across (`consumed`).
    bool consumesBinding = false;
    // The parameters the body names, and the variables of the body around a lambda.
    // Every path into the body has them.
    std::vector<const sema::Symbol*> named;
};

Survey survey(const Body& body, const ast::LambdaExpr* lambda, sema::SemaContext& ctx) {
    Survey out;
    std::unordered_set<const sema::Symbol*> seen;
    const auto ownedLocal = [&](const ast::Expr* e) {
        const ast::Expr* const at = peel(e);
        if (!dynamic_cast<const ast::IdentifierExpr*>(at)) return false;
        const sema::Symbol* const s = ctx.exprSymbol(*at);
        if (!dynamic_cast<const sema::LocalSymbol*>(s) &&
            !dynamic_cast<const sema::ParameterSymbol*>(s))
            return false;
        const sema::TypeRef* const t = ctx.exprType(*at);
        return t && t->kind != sema::TypeRef::Kind::Unit &&
               (t->kind != sema::TypeRef::Kind::Primitive ||
                t->primitive == sema::PrimitiveType::Object);
    };
    auto onExpr = [&](const ast::Expr& e) {
        if (const auto* u = dynamic_cast<const ast::UnaryExpr*>(&e))
            out.consumesBinding =
                out.consumesBinding || (u->op == "move" && ownedLocal(u->operand.get()));
        out.consumesBinding = out.consumesBinding ||
                              dynamic_cast<const ast::MarkedTransferExpr*>(&e) != nullptr;
        const bool isName = dynamic_cast<const ast::IdentifierExpr*>(&e) != nullptr;
        if (!isName && !dynamic_cast<const ast::MemberAccessExpr*>(&e) &&
            !dynamic_cast<const ast::NullCondMemberExpr*>(&e) &&
            !dynamic_cast<const ast::MarkedTransferExpr*>(&e))
            return;
        const sema::Symbol* const s = ctx.exprSymbol(e);
        if (!s) return;
        if (const auto* f = dynamic_cast<const sema::FieldSymbol*>(s)) {
            const char* kind = nullptr;
            out.namesOwnedField =
                out.namesOwnedField ||
                (f->parent && f->parent->kind == ast::TypeDeclKind::Class &&
                 (hasModifier(*f, "owned") ||
                  common::isMoveOnlyValueType(ctx.exprType(e), ctx, kind)));
            return;
        }
        const bool param = dynamic_cast<const sema::ParameterSymbol*>(s) != nullptr;
        const bool outer =
            lambda && dynamic_cast<const sema::LocalSymbol*>(s) && s->decl &&
            (s->decl->span.begin.offset < lambda->span.begin.offset ||
             s->decl->span.begin.offset >= lambda->span.end.offset);
        if ((param || outer) && seen.insert(s).second) out.named.push_back(s);
    };
    // A marked initializer or right-hand side, an overwrite of a local, and a store of
    // a named local where the place may take it without a marker (K3.1).
    auto onStmt = [&](const ast::Stmt& s) {
        if (const auto* d = dynamic_cast<const ast::LocalDecl*>(&s)) {
            out.consumesBinding = out.consumesBinding || d->initializerHasOwnedMarker;
        } else if (const auto* as = dynamic_cast<const ast::AssignmentStmt*>(&s)) {
            out.consumesBinding =
                out.consumesBinding || as->valueHasOwnedMarker ||
                ownedLocal(as->target.get()) ||
                (!dynamic_cast<const ast::IdentifierExpr*>(peel(as->target.get())) &&
                 ownedLocal(as->value.get()));
        }
    };
    body.walk(onExpr, onStmt);
    return out;
}

void check(const Body& body, sema::SemaContext& ctx, const FieldPathQueries& queries) {
    const Survey whole = survey(body, nullptr, ctx);
    if (!whole.namesOwnedField && !whole.consumesBinding) return;
    std::vector<const ast::LambdaExpr*> lambdas, again;
    const std::unordered_set<Root> captured =
        assignedIn(body, ctx, /*everywhere=*/false, lambdas);
    FieldPaths(ctx, queries, queries.allowParamRoots, nullptr)
        .run(body.statements, body.expression, captured, whole.named);
    if (lambdas.empty()) return;
    // A lambda sees a variable of the body around it as a parameter, a stable one only
    // where nothing assigns it.
    const std::unordered_set<Root> assigned =
        assignedIn(body, ctx, /*everywhere=*/true, again);
    for (const ast::LambdaExpr* l : lambdas) {
        if (!l->isBlockBody) continue;
        const Body inner{&l->stmts, nullptr};
        const Survey own = survey(inner, l, ctx);
        if (own.namesOwnedField || own.consumesBinding)
            FieldPaths(ctx, queries, /*allowParamRoots=*/true, l)
                .run(inner.statements, nullptr, assigned, own.named);
    }
}

} // namespace

void checkFieldPaths(const StmtList& body, sema::SemaContext& ctx,
                     const FieldPathQueries& queries) {
    check(Body{&body, nullptr}, ctx, queries);
}

void checkFieldPathsOfExpression(const ast::Expr& body, sema::SemaContext& ctx,
                                 const FieldPathQueries& queries) {
    check(Body{nullptr, &body}, ctx, queries);
}

} // namespace bezel::ownership
