//! case: s28_14_9988
//! doc: spec
//! section: 28.14
//! title: an owned-return extension member may not keep its scoped callback in the extended value
//! rule: an instance or extension method whose return is `owned`: both the receiver and the
//!   returned object
//! expect: reject
//! diagnostic: scoped
//! issue: 9275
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
extension Holder
  public method Keep(scoped h: () -> ()): owned Token
    this.Set(h);
    return new Token();
  end Keep;
end extension;
public class Program
  public static method Main(): int
    using var k := new Holder();
    do
      var n := 0;
      using var t := k.Keep(lambda() => do n := n + 1; end);
    end;
    k.Fire();
    return 0;
  end Main;
end Program;
