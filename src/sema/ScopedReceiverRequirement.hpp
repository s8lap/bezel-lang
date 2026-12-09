#pragma once

// fix #9293 fix-forward 2 (§9.4, §3.6 rule 2, §2.8.2 clause 2, §28.14,
// v0.361) — the NARROW side channel that carries a PUBLIC generic record's
// §28.14 receiver-capture requirement across a module boundary.
//
// THE QUESTION. A member of `public record Rec<T>(x: T)` may hand a closure
// over its receiver (`this.Get`, a lambda over `this`, the bare `Get`) to a
// `scoped` parameter whose call's bounding object resolves to nothing. §9.4:
// "For a generic value kind both counts are read at each instantiation (§3.6
// rule 2)" — so the closure is capture-free at `Rec<int>` and capture-bearing
// at `Rec<C>` for a class `C` (§9.7: "Reference-typed fields in records are
// always borrows"), and §28.14 rejects only the latter. §3.6 rule 2 makes the
// requirement the constructed type's, "checked at every site that names it".
// The exporting module judges its own sites; a site in an IMPORTING module is
// judged there, and the importer cannot see the member's body.
//
// THIS FILE carries the requirement across the two boundaries:
//
//   * LOCAL -> LIBRARY. The ownership pass publishes, for a local `public`
//     generic record, the names of the type parameters whose substitution by
//     a borrow-carrying type makes the receiver value hold a borrow; the
//     METADATA BUILDER ships them (`MetaGenericParam::
//     requiresBorrowFreeReceiver`).
//
//   * LIBRARY -> IMPORTER. The MODULE LOADER reads the flags back and records
//     them here; the importer's ownership pass rejects every site that names
//     the record at a borrow-carrying argument for a flagged parameter.
//
// A type is either local or imported, never both, so ONE table serves both
// directions. A header of its own, not a field on `sema::TypeSymbol`, for the
// reason `sema/RefParamStoreSummary.hpp` gives (Symbol.hpp is included by
// every test translation unit).
//
// THREAD-SAFETY / LIFETIME. One compilation is single-threaded, and the
// driver `reset`s the table as each compilation creates its SemaContext,
// before the loader publishes — so an entry keyed by an earlier
// compilation's symbol address is never read back as a later one's.

#include <string>
#include <unordered_map>
#include <vector>

namespace bezel::sema {
struct TypeSymbol;
}  // namespace bezel::sema

namespace bezel::scopedreq {

namespace detail {
inline std::unordered_map<const bezel::sema::TypeSymbol*,
                          std::vector<std::string>>&
table() {
    static std::unordered_map<const bezel::sema::TypeSymbol*,
                              std::vector<std::string>>
        t;
    return t;
}
}  // namespace detail

// Record `ts`'s flagged type-parameter names (merged with any already
// recorded).
inline void publish(const bezel::sema::TypeSymbol* ts,
                    const std::vector<std::string>& params) {
    if (!ts || params.empty()) return;
    std::vector<std::string>& cur = detail::table()[ts];
    for (const std::string& p : params) {
        bool seen = false;
        for (const std::string& c : cur)
            if (c == p) {
                seen = true;
                break;
            }
        if (!seen) cur.push_back(p);
    }
}

// The flagged names recorded for `ts`, or null.
inline const std::vector<std::string>* paramsOf(
    const bezel::sema::TypeSymbol* ts) {
    if (!ts) return nullptr;
    auto it = detail::table().find(ts);
    return it == detail::table().end() ? nullptr : &it->second;
}

// Every recorded entry (the importer's join walks the imported ones).
inline const std::unordered_map<const bezel::sema::TypeSymbol*,
                                std::vector<std::string>>&
all() {
    return detail::table();
}

inline void reset() { detail::table().clear(); }

}  // namespace bezel::scopedreq
