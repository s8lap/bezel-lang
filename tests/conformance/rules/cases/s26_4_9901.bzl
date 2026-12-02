//! case: s26_4_9901
//! doc: spec
//! section: 26.4
//! title: an inherited member under a swapped base clause reads at the block's parameters (reject)
//! rule: each bare single-segment non-nullable identifier introduces a fresh block-level type
//!   parameter
//! cites: 26.4, 5.1, 12.1
//! expect: reject
//! diagnostic: type parameter
//! issue: 10106
//! notes: Harvested from rev-c48b (#10106) (h14). Twin: the same file with the signature swapped to
//!   the other block parameter.
module Conf;
// trace: The head Pair<V, K> introduces block V at position 0 (Pair's K) and block K at position 1 (Pair's V). Pair: Base<V, K> gives Base's K := Pair's V and Base's V := Pair's K, so this.Echo has type (Pair's V) -> (Pair's V) = (block K) -> (block K). F(x: V): V passes a block V where block K is needed and returns block K as block V: no §5.1 conversion between distinct type parameters, so rejected at F's body. Delete-test: the accept twin is the same file.

class Base<K, V>
  public method Echo(x: K): K => x;
end Base;

class Pair<K, V>: Base<V, K>
  public a: K;
  public constructor(x: K)
    a := x;
  end constructor;
end Pair;

extension Pair<V, K>
  public method F(x: V): V => this.Echo(x);
end;
