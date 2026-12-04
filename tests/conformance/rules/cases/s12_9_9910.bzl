//! case: s12_9_9910
//! doc: spec
//! section: 12.9
//! title: a METHOD type parameter may not carry a variance marker
//! rule: Classes, records, and concrete generic types are always invariant — and
//!   the variance markers are **interface-only syntax**: `in`/`out` on a
//!   generic parameter of a class, record, method, or type alias
//!   ([§27.8](#sec-type-aliases)) is a **compile error**
//! cites: 12.9, 14.1
//! expect: reject
//! diagnostic: variance
//! notes: Harvested from the #6363 review (rev-n01's
//!   c3_method_variance_marker_rejected). The method arm of the sentence; the
//!   class arm is the corpus's s12_9_0003 and the record arm is s12_9_9909. The accepting
//!   twin is the same method without the marker (`public method M<T>(x: T)`).
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: `public method M<out T>(x: T)` puts a variance marker on a METHOD
// type parameter. §12.9 makes that a compile error, so the declaration is
// rejected at the type parameter and nowhere else.

public class C3Host
  public method M<out T>(x: T): int
    return 0;
  end M;
end C3Host;
