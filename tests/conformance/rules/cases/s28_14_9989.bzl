//! case: s28_14_9989
//! doc: spec
//! section: 28.14
//! title: an iterator method that returns owned may not store its scoped callback in a field of this
//! rule: an instance or extension method whose return is `owned`: both the receiver and the
//!   returned object
//! cites: 29.11
//! expect: reject
//! diagnostic: scoped
//! issue: 9275
module Conf;
import System;
import System.Collections;
public class Holder
  private scoped _h: (() -> ())?;
  public constructor() end constructor;
  public method Set(scoped h: () -> ()) _h := h; end Set;
  public method Fire() _h?(); end Fire;
end Holder;
public class Token
end Token;
public class K
  private scoped _h: (() -> ())?;
  public constructor() end constructor;
  public method Walk(scoped h: () -> ()): owned IEnumerable<int>
    _h := h;
    yield return 1;
  end Walk;
  public method Fire() _h?(); end Fire;
end K;
public class Program
  public static method Main(): int
    using var k := new K();
    do
      var n := 0;
      using var tk := k.Walk(lambda() => do n := n + 1; end);
      for var x in tk do Console.WriteLine(x); end;
    end;
    k.Fire();
    return 0;
  end Main;
end Program;
