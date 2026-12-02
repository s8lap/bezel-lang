//! case: s26_4_9945
//! doc: spec
//! section: 26.4
//! title: head names equal to the extended type's own names keep position identity: K is not a V
//! rule: since the head binds names and states no equality between positions
//! cites: 5.1, 26.4
//! expect: reject
//! diagnostic: is not implicitly convertible to the type parameter
//! issue: 10072
//! notes: Harvested from the rev-m60 (#10072) review (probe s26_4_cand_07)
module Conf;
// trace: the block binds K at position 0 and V at position 1, the same names as the type's own. this.a is a K; F returns V. Unconstrained distinct parameters: no 5.1 conversion, refused.
public class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V)
    a := x;
    b := y;
  end constructor;
end Pair;
extension Pair<K, V>
  public method F(): V => this.a;
end extension;
