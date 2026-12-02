//! case: s26_4_0023
//! doc: spec
//! section: 26.4
//! title: a permuted extension head rejects the class's V member returned at the block's V
//! rule: The binding rule applies at **any nesting depth** of the extended type's argument positions
//! cites: 5.1
//! expect: reject
//! diagnostic: convert
//! notes: Harvested from rev-c55 (#10145). Rejecting twin of the paired accept.
module Conf;
// trace: In extension Pair<V, K> the head binds block V to the receiver's first argument (the class's K) and block K to its second (the class's V). Arr() is Array<block K>; F's declared return is Array<block V>. Two distinct type parameters, and Array<T> converts only at identical arguments (5.1 identity), so the return is rejected.
class Pair<K, V>
  public a: K;
  public b: V;

  public constructor(x: K, y: V)
    a := x;
    b := y;
  end constructor;
  public method Arr(): owned Array<V> => new Array<V>();
end Pair;

extension Pair<V, K>
  public method F(): owned Array<V> => this.Arr();
end;
