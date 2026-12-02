//! case: s26_4_9941
//! doc: spec
//! section: 26.4
//! title: the second extended-type parameter is refused where the first-position block parameter is required
//! rule: since the head binds names and states no equality between positions
//! cites: 5.1, 26.4
//! expect: reject
//! diagnostic: is not implicitly convertible to the type parameter
//! issue: 10072
//! notes: Harvested from the rev-m60 (#10072) review (probe s26_4_cand_02)
module Conf;
// trace: this.b is a Q (position 1); F returns P (position 0). P and Q are unconstrained block parameters; the only type-parameter row of 5.1 converts a type parameter to an interface or class its constraints guarantee, and neither is constrained. Refused.
public class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V)
    a := x;
    b := y;
  end constructor;
end Pair;
extension Pair<P, Q>
  public method F(): P => this.b;
end extension;
