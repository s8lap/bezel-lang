//! case: s26_4_9961
//! doc: spec
//! section: 26.4
//! title: two extension blocks over one class call each other at the same type-parameter position
//! rule: each bare single-segment non-nullable identifier introduces a fresh block-level type parameter
//! cites: 26.4, 5.1
//! expect: accept
//! issue: 10106
//! notes: Harvested from the #10106 review (rev-c43, REJECT review). A spec-decided must-still-admit control.
module Conf;
// trace: both heads name Pair's second parameter K, so in each block K is position 1 (Pair's V). G(): K in block one is position 1; the receiver is block two's this, whose position 1 is also K, so F(): K => this.G() is an identity at position 1.

public class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V)
    a := x;
    b := y;
  end constructor;
end Pair;

extension Pair<X, K>
  public method G(): K => this.b;
end;

extension Pair<V, K>
  public method F(): K => this.G();
end;
