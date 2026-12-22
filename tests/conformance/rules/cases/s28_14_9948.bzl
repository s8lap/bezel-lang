//! case: s28_14_9948
//! doc: spec
//! section: 28.14
//! title: a constructor forward inside a locally invoked closure in the callee is rejected
//! rule: The bound covers every callee-side use the closure body makes of the parameter
//! cites: 28.14
//! expect: reject
//! diagnostic: scoped
//! issue: 9410
module Conf;

public class Counter
  private _n: int := 0;
  public method Hit() _n := _n + 1; end Hit;
  public method HitI(t: int) _n := _n + 1; end HitI;
  public property N: int => _n;
end Counter;
public class Holder
  private scoped _h: (() -> ())?;
  public constructor() end constructor;
  public constructor(scoped h: () -> ()) _h := h; end constructor;
  public method Set(scoped h: () -> ()) _h := h; end Set;
  public method Fire() _h?(); end Fire;
end Holder;
public class Token
  public constructor() end constructor;
end Token;
public class K
  private owned _o: Holder? := null;
  public method H(scoped h: () -> ())
    var f := lambda() => do _o := new Holder(h); end;
    f();
  end H;
end K;
public class Program
  public static method Main()
    Console.WriteLine("done");
  end Main;
end Program;
