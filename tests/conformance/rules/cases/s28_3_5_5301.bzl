//! case: s28_3_5_5301
//! doc: spec
//! section: 28.3.5
//! title: an owned-returning static method result is accepted into an owned field
//! rule: Owned — an admissible static signature
//! cites: 28.3.4
//! expect: accept
//! issue: 10206
//! notes: Admitting twin of the plain-static rejection: with `owned IList<R>` the
//!   static callee is Owned. Accepted on the base and tip. The reviewer's probe
//!   also reassigned a borrow `this.L!` into an owned-state local; that
//!   statement is dropped here (not decided by this rule).
module M;
class R public constructor() end constructor; end R;
class G
  public static method Lst(): owned IList<R>
    var arr: Array<R> := [new R(), new R()]; return arr;
  end Lst;
end G;
class H
  public owned L: IList<R>? := null;
  public method Fill() L := G.Lst(); end Fill;
end H;
class C
end C;
