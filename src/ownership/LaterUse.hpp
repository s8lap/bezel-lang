#pragma once

// §39.2: "A borrow is live at a consume site when some path from the site reaches a later
// use of it". This walk follows the paths of one body through the statement tree. A `try`
// is read as K5.5 says: any statement of its block may raise and leads to every `catch` arm
// and to the `finally`, with the state before it and with each state that it reaches.

#include <cstdint>
#include <unordered_set>
#include <vector>

#include "ownership/ExprWalker.hpp"
#include "sema/SemaContext.hpp"

namespace bezel::ownership {

struct LaterUses {
    // Whether the consume stands in a `try` statement, in a body that the walk knows all of.
    // The rest says nothing otherwise.
    bool inTry = false;
    // The reads of the holder, by offset, that some path from the consume comes to before
    // the holder gets another value.
    std::unordered_set<std::uint32_t> reached;
    // Whether, on such a path, a closure that reads the holder may run where no read of the
    // holder is written, or there is a step that the walk does not know.
    bool closureRuns = false;
};

// Whether `call` is skipped where what stands before a `?.` of its chain is null (§7.5).
// A `!` ends the chain: it raises on null.
bool behindNullTest(const ast::CallExpr& call);

// `reads` are the offsets at which `holder` is read in `body`. `callBounded` are the
// arguments of `body` that a call runs only while it runs (§40.1).
LaterUses laterUsesAfter(const StmtList& body, std::uint32_t consume,
                         const sema::Symbol& holder,
                         const std::vector<std::uint32_t>& reads,
                         const std::unordered_set<const ast::Expr*>& callBounded,
                         const sema::SemaContext& ctx);

}  // namespace bezel::ownership
