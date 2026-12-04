//! case: s12_9_9909
//! doc: spec
//! section: 12.9
//! title: a RECORD type parameter may not carry a variance marker
//! rule: Classes, records, and concrete generic types are always invariant — and
//!   the variance markers are **interface-only syntax**: `in`/`out` on a
//!   generic parameter of a class, record, method, or type alias
//!   ([§27.8](#sec-type-aliases)) is a **compile error**
//! cites: 12.9, 14.1
//! expect: reject
//! diagnostic: variance
//! notes: Harvested from the #6363 review (rev-n01's
//!   c2_record_variance_marker_rejected). The record arm of the sentence; the
//!   class arm is the corpus's s12_9_0003 and the method arm is s12_9_9910. The accepting
//!   twin is the same record without the marker (`public record RBox2<T>`).
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: `public record RBox2<in T>` puts a variance marker on a RECORD type
// parameter. §12.9 makes that a compile error, so the declaration is rejected
// at the type parameter and nowhere else.

public record RBox2<in T>
end RBox2;
