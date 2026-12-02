//! case: s26_4_9903
//! doc: spec
//! section: 26.4
//! title: an interface member over a permuted head reads at the block's parameters (reject)
//! rule: each bare single-segment non-nullable identifier introduces a fresh block-level type
//!   parameter
//! cites: 26.4, 5.1
//! expect: reject
//! diagnostic: type parameter
//! issue: 10106
//! notes: Harvested from rev-c48b (#10106) (h14). Twin: the same file with the return type swapped.
module Conf;
// trace: Block K is at position 1 (Pair's V); the parameter x: IGet<K> is spelled in the block's vocabulary, so x.Get() is of type block K. F declares V: block K returned as block V, no §5.1 conversion between distinct type parameters, rejected at F's body.

interface IGet<K>
  method Get(): K;
end IGet;

class Pair<K, V>: IGet<V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V)
    a := x;
    b := y;
  end constructor;
  public method Get(): V => this.b;
end Pair;

extension Pair<V, K>
  public method F(x: IGet<K>): V => x.Get();
end;
