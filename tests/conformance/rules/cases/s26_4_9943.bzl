//! case: s26_4_9943
//! doc: spec
//! section: 26.4
//! title: where Q: P does not admit a P where a Q is required
//! rule: and by these three relations only
//! cites: 14.2, 26.4
//! expect: reject
//! diagnostic: is not implicitly convertible to the type parameter
//! issue: 10072
//! notes: Harvested from the rev-m60 (#10072) review (probe s26_4_cand_04)
module Conf;
// trace: where Q: P gives T := Q, U := P: a Q-typed value is usable at a P position, not the reverse. this.a is a P and F returns Q: no conversion, refused.
public class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V)
    a := x;
    b := y;
  end constructor;
end Pair;
extension Pair<P, Q> where Q: P
  public method F(): Q => this.a;
end extension;
