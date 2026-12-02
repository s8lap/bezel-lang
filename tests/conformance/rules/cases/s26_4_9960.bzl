//! case: s26_4_9960
//! doc: spec
//! section: 26.4
//! title: locals typed by a permuted extension head's block parameters are admitted at their own positions
//! rule: each bare single-segment non-nullable identifier introduces a fresh block-level type parameter
//! cites: 26.4, 5.1
//! expect: accept
//! issue: 10106
//! notes: Harvested from the #10106 review (rev-c43, REJECT: the fix is not on staging). A spec-decided must-still-admit control. The cross-position reject shape is not harvested: the current compiler admits it, so it is a defect candidate for #10106.
module Conf;
// trace: the head Pair<V, K> introduces block parameters V (position 0, Pair's K) and K (position 1, Pair's V). this.b has Pair's V = position 1 = block K, so `var y: K := this.b` is an identity; this.a is position 0 = block V, so w: V := z is an identity; return y: K matches F's K.

public class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V)
    a := x;
    b := y;
  end constructor;
end Pair;

extension Pair<V, K>
  public method F(): K
    var y: K := this.b;
    var z := this.a;
    var w: V := z;
    return y;
  end F;
end;
