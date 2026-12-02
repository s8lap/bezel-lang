//! case: s26_4_9942
//! doc: spec
//! section: 26.4
//! title: where P: Q admits a P where a Q is required inside an extension block
//! rule: a substitution S for `T` satisfies `where T: U` exactly when S is non-nullable and is a *subtype of* the substitution for `U`
//! cites: 14.2, 26.4
//! expect: accept
//! issue: 10072
//! notes: Harvested from the rev-m60 (#10072) review (probe s26_4_cand_03)
module Conf;
// trace: where P: Q is the 14.2 Type-parameter bound with T := P, U := Q: a P-typed value is usable in any Q-typed position. this.a is a P, F returns Q: admitted.
public class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V)
    a := x;
    b := y;
  end constructor;
end Pair;
extension Pair<P, Q> where P: Q
  public method F(): Q => this.a;
end extension;
