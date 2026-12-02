//! case: s26_4_0025
//! doc: spec
//! section: 26.4
//! title: a permuted extension head rejects the depth-2 result returned at the block's V
//! rule: The binding rule applies at **any nesting depth** of the extended type's argument positions
//! cites: 5.1
//! expect: reject
//! diagnostic: convert
//! notes: Harvested from rev-c55 (#10145). Rejecting twin of the paired accept.
module Conf;
// trace: In extension Pair<V, K> the head binds block V to the receiver's first argument (the class's K) and block K to its second (the class's V). Nest() is Array<Array<block K>>; F declares Array<Array<block V>>. Distinct type parameters at depth 2, no conversion: rejected.
class Pair<K, V>
  public a: K;
  public b: V;

  public constructor(x: K, y: V)
    a := x;
    b := y;
  end constructor;
  public method Nest(): owned Array<Array<V>> => new Array<Array<V>>();
end Pair;

extension Pair<V, K>
  public method F(): owned Array<Array<V>> => this.Nest();
end;
