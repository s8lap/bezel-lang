//! case: s26_4_9944
//! doc: spec
//! section: 26.4
//! title: a head parameter at the first position is refused where a nested-head parameter is required
//! rule: since the head binds names and states no equality between positions
//! cites: 5.1, 26.4
//! expect: reject
//! diagnostic: is not implicitly convertible to the type parameter
//! issue: 10072
//! notes: Harvested from the rev-m60 (#10072) review (probe s26_4_cand_05)
module Conf;
// trace: the head binds P at position 0 and, at any nesting depth, A and B inside position 1 (26.4). this.a is the position-0 value, a P; F returns A, a different unconstrained parameter. No conversion in 5.1: refused.
public class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V)
    a := x;
    b := y;
  end constructor;
end Pair;
extension Pair<P, Pair<A, B>>
  public method F(): A => this.a;
end extension;
