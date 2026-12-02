//! case: s26_4_0022
//! doc: spec
//! section: 26.4
//! title: a permuted extension head reads a class member typed at the class's V as the block's K
//! rule: The binding rule applies at **any nesting depth** of the extended type's argument positions
//! cites: 5.1
//! expect: accept
//! notes: Harvested from rev-c55 (#10145). Admitting twin of the paired reject.
module Conf;
// trace: In extension Pair<V, K> the head binds block V to the receiver's first argument (the class's K) and block K to its second (the class's V). Arr() has the class's Array<V>, which is the block's Array<K>. F returns Array<K>: identical types, admitted.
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
  public method F(): owned Array<K> => this.Arr();
end;
