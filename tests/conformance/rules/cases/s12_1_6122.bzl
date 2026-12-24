//! case: s12_1_6122
//! doc: spec
//! section: 12.1
//! title: an override whose own type parameter sits in the class-parameter slot is rejected
//! rule: Visibility,
//!   return type, parameter types, and parameter modifiers must match the
//!   base member exactly, with one allowance: an override may declare a
//!   parameter as `T?` where the overridden member declares `T` — the same
//!   contravariant nullability widening §11.2 grants interface
//!   implementations, admitted here for the same recorded reason (the
//!   override accepts more inputs than the virtual slot promises to pass; the
//!   reasoning applies verbatim), and limited as §11.2 limits it, to a
//!   by-value parameter: a `ref`, `out` or `out owned` parameter's type
//!   matches the overridden member's exactly.
//! cites: 12.1, 14.1
//! expect: reject
//! diagnostic: does not match the base member
//! issue: 6122
//! notes: The
//!   issue's own program (#6122): `class K<T>: A<T>` overriding the abstract
//!   `P<T>(f: Pair<S, T>)` as `P<U>(f: Pair<U, T>)` — the override's own type
//!   parameter occupies the base's CLASS-parameter slot, so the parameter
//!   types do not match. The interface-conformance path rejected this shape
//!   already, and §12.1 requires the parameter types to match the base member
//!   exactly (the sentence above, with its one `T?` allowance), so the
//!   override path refuses it too. The accepting twin is s12_1_6123.

module Conf;

public record Pair<S, T>(A: S, B: T);

public abstract class A<S>
  public abstract method P<T>(f: Pair<S, T>): int;
end A;

public class K<T>: A<T>
  public override method P<U>(f: Pair<U, T>): int => 0;
end K;
