//! case: s28_14_9990
//! doc: spec
//! section: 28.14
//! title: a conditional over two forwarding calls is not read through as a returned forward
//! rule: a binding of it returned later, a conditional over two such calls, and a store into a
//!   `scoped` field of an object the callee constructs and returns are not read through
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
public class K
  private owned readonly _ev: EventSource<int> := new EventSource<int>();
  public constructor() end constructor;
  public method On(b: bool, scoped h: (int) -> ()): owned Subscription
    => (if b then _ev.Subscribe(h) else _ev.Subscribe(h));
end K;
public class Program
  public static method Main(): int
    using var k := new K();
    using var s := k.On(true, lambda(x: int) => Console.WriteLine(x));
    return 0;
  end Main;
end Program;
