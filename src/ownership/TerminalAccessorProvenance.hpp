#pragma once

// fix #3302 / #8496 (spec §29.11 "The terminal-accessor provenance warning",
// §29.2 "Iterator yield ownership", v0.360; proposals 0112/0113): a call to a
// CLASS-ELEMENT TERMINAL ACCESSOR (`First`/`FirstOrNull`/`Last`/`LastOrNull`/
// `Single`/`SingleOrNull`, with their predicate forms; `ElementAt`/
// `ElementAtOrNull`; the no-selector `Min()`/`Max()`/`MinOrNull()`/
// `MaxOrNull()`; `Aggregate(seed, fold)` on its receiver leg) draws a WARNING
// iff the receiver's statically-tracked provenance roots at a directly-called,
// same-unit iterator method at least one of whose `yield return` sites is
// ENUMERATOR-OWNED — minting (a fresh producer, a `move` result) or adopting
// (an unmarked read of a name the iterator's own frame OWNS: an owned local, a
// `using var` holding an owned value, an `owned` parameter). The accessor
// disposes its internal enumerator before it returns, so the borrow it hands
// back is dead on arrival.
//
// The warning changes no acceptance. See TerminalAccessorProvenance.cpp for
// the trace (what is followed, what stays silent) and the recorded
// under-approximations.

namespace bezel::ast { struct SourceFile; }
namespace bezel::sema { class SemaContext; }

namespace bezel::ownership {

// Walks every body the unit declares and reports one Warning per terminal
// accessor call whose receiver roots at an enumerator-owned iterator.
void checkTerminalAccessorProvenance(const ast::SourceFile& src,
                                     sema::SemaContext& ctx);

}  // namespace bezel::ownership
