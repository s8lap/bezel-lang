//! case: s14_2_9976
//! doc: spec
//! section: 14.2
//! title: a type-parameter bound is satisfied by the identical substitution at (), [2]int and a function type
//! rule: a substitution S for `T` satisfies `where T: U` exactly when S is non-nullable and is a *subtype of* the substitution for `U` — identical to it,
//! cites: 14.2
//! expect: accept
//! issue: 10139
//! notes: Harvested from rev-m94 (a3); the #10139/#10140 fix refuses interface bounds and must leave a type-parameter bound alone.
module Conf;
// trace: P<U, T> has `where T: U`; each use substitutes the same type for U and T, which is identical to it, so the bound holds for (), [2]int and (int) -> int.
public class P<U, T> where T: U
end P;

public class Use
  private _a: P<(), ()>?;
  private _b: P<[2]int, [2]int>?;
  private _c: P<(int) -> int, (int) -> int>?;
end Use;
