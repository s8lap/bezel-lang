//! case: s26_4_0027
//! doc: spec
//! section: 26.4
//! title: a permuted extension head rejects a function-typed member returned at the block's V slot
//! rule: The binding rule applies at **any nesting depth** of the extended type's argument positions
//! cites: 5.1
//! expect: reject
//! diagnostic: convert
//! notes: Harvested from rev-c55 (#10145). Rejecting twin of the paired accept.
module Conf;
// trace: In extension Pair<V, K> the head binds block V to the receiver's first argument (the class's K) and block K to its second (the class's V). Fn() is (block K) -> int; F declares (block V) -> int. The parameter slots are distinct type parameters; the function type's slot-wise rule (27.1.1) admits no conversion between them: rejected.
class Pair<K, V>
  public a: K;
  public b: V;

  public constructor(x: K, y: V)
    a := x;
    b := y;
  end constructor;
  public method Fn(): (V) -> int => lambda(x: V) => 1;
end Pair;

extension Pair<V, K>
  public method F(): (V) -> int => this.Fn();
end;
