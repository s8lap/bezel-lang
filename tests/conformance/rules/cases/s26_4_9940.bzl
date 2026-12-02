//! case: s26_4_9940
//! doc: spec
//! section: 26.4
//! title: block parameters at their own argument positions convert to themselves
//! rule: each bare single-segment non-nullable identifier introduces a fresh block-level type parameter
//! cites: 5.1, 26.4
//! expect: accept
//! issue: 10072
//! notes: Harvested from the rev-m60 (#10072) review (probe s26_4_cand_01)
module Conf;
// trace: the head binds P at position 0 (K) and Q at position 1 (V) (26.4 Type-parameter binding). this.a is a P and F returns P; this.b is a Q and G returns Q: identity (5.1). Admitted.
public class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V)
    a := x;
    b := y;
  end constructor;
end Pair;
extension Pair<P, Q>
  public method F(): P => this.a;
  public method G(): Q => this.b;
end extension;
