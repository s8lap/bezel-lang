//! case: s28_14_9991
//! doc: spec
//! section: 28.14
//! title: a property getter may not pass a method reference over this to a scoped parameter through a borrow
//! rule: A chain containing a non-owned (borrow) field hop, an indexer, a getter, or an
//!   intervening call resolves no bounding object
//! expect: reject
//! diagnostic: scoped
//! issue: 11001
module Conf;
import System;
public class Holder
  private scoped _h: (() -> ())?;
  public constructor() end constructor;
  public method Set(scoped h: () -> ()) _h := h; end Set;
  public method Fire() _h?(); end Fire;
end Holder;
public class Token
end Token;
public class Keeper
  private scoped _h: (() -> ())?;
  public constructor() end constructor;
  public method Take(scoped h: () -> ()): int
    _h := h;
    return 1;
  end Take;
  public method Fire() _h?(); end Fire;
end Keeper;
public class K
  private _b: Keeper;
  private _n: int := 3;
  public constructor(b: Keeper) _b := b; end constructor;
  public method Show() Console.WriteLine(_n); end Show;
  public property X: int => _b.Take(Show);
end K;
public class Program
  public static method Main(): int
    using var hh := new Keeper();
    do
      using var k := new K(hh);
      Console.WriteLine(k.X);
    end;
    hh.Fire();
    return 0;
  end Main;
end Program;
