//! case: s26_4_0026
//! doc: spec
//! section: 26.4
//! title: a permuted extension head maps a function-typed member's parameter slot to the block's K
//! rule: The binding rule applies at **any nesting depth** of the extended type's argument positions
//! cites: 5.1
//! expect: accept
//! notes: Harvested from rev-c55 (#10145). Admitting twin of the paired reject.
module Conf;
// trace: In extension Pair<V, K> the head binds block V to the receiver's first argument (the class's K) and block K to its second (the class's V). Fn() is (class V) -> int = (block K) -> int; F declares (K) -> int: identical function types, admitted.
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
  public method F(): (K) -> int => this.Fn();
end;
