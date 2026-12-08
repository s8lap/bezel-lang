//! case: s25_2_8801
//! doc: spec
//! section: 25.2
//! title: an ordering operator on Math.Min over a type parameter bounded only
//!   by IComparable is rejected
//! rule: A generic type parameter declares no operators of its own
//! cites: 25.2, 11.8, 14.2
//! expect: reject
//! diagnostic: operator
//! issue: 10448
//! notes: Harvested from the rev-10448 review (corpus-candidates,
//!   p20_ternary_cmp).
module Conf;
// trace: Math.Min(a, b) has type T, a type parameter whose only constraint is IComparable<T>. A type parameter declares no operators of its own and IComparable<T> declares none, so the candidate set for `<` is empty and the expression is rejected.

public class Program
  public static method Gen<T>(a: T, b: T): bool where T: IComparable<T>
    return Math.Min(a, b) < a;
  end Gen;
end Program;
