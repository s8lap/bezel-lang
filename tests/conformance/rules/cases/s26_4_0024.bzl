//! case: s26_4_0024
//! doc: spec
//! section: 26.4
//! title: a permuted extension head applies positionally one level deeper inside Array<Array<V>>
//! rule: The binding rule applies at **any nesting depth** of the extended type's argument positions
//! cites: 5.1
//! expect: accept
//! notes: Harvested from rev-c55 (#10145). Admitting twin of the paired reject.
module Conf;
// trace: In extension Pair<V, K> the head binds block V to the receiver's first argument (the class's K) and block K to its second (the class's V). Nest() has the class's Array<Array<V>> = Array<Array<block K>>; F returns exactly that type, admitted at depth 2.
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
  public method F(): owned Array<Array<K>> => this.Nest();
end;
