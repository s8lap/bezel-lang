//! case: s28_6_5301
//! doc: spec
//! section: 28.6
//! title: a plain static IList-returning call stored into an owned field is a borrow and is rejected
//! rule: A borrow stored into an owned location — an `owned` field, an
//!   owning-collection slot, or an owned-state binding
//! cites: 28.3.5
//! expect: reject
//! diagnostic: borrow cannot be stored
//! issue: 10206
//! notes: A static callee with a plain concrete return type is not announced owned
//!   (28.3.5), so the stored value is a borrow. Accepted on the base, rejected
//!   on the tip.
module M;
class R public constructor() end constructor; end R;
class G
  public static method Lst(): IList<R>
    var a: Array<R> := [new R(), new R()];
    return a;
  end Lst;
end G;
class H
  public owned L: IList<R>? := null;
  public method Fill() L := G.Lst(); end Fill;
end H;
class C
  public static method Main(): int
    using var h := new H();
    h.Fill();
    return 0;
  end Main;
end C;
