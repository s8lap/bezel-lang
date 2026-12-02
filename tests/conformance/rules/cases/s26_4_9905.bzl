//! case: s26_4_9905
//! doc: spec
//! section: 26.4
//! title: a lambda over a permuted head is typed at the block's parameters (reject)
//! rule: each bare single-segment non-nullable identifier introduces a fresh block-level type
//!   parameter
//! cites: 26.4, 5.1, 27.3
//! expect: reject
//! diagnostic: type parameter
//! issue: 10106
//! notes: Harvested from rev-c48b (#10106) (h14). Twin: the same file with the block parameter
//!   swapped.
module Conf;
// trace: Pair's a is its K (position 0), which the head Pair<V, K> names block V. The lambda body this.a has type block V. g: () -> K asks block V to convert to block K: no §5.1 conversion, rejected at the lambda (single site, F's return of g() then agrees with g).

class Pair<K, V>
  public a: K;
  public constructor(x: K)
    a := x;
  end constructor;
end Pair;

extension Pair<V, K>
  public method F(): K
    var g: () -> K := lambda() => this.a;
    return g();
  end F;
end;
