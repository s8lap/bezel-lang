//! case: s28_14_9957
//! doc: spec
//! section: 28.14
//! title: a scoped callback may be placed in an inherited protected owned field
//! rule: are severed by `this`
//! cites: 28.14
//! expect: run
//! output: 1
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
public class B
  protected owned _o: Holder? := null;
  public constructor() end constructor;
  public method Fire() _o?.Fire(); end Fire;
end B;
public class K: B
  public constructor() base(); end constructor;
  public method M(scoped h: () -> ()) _o := new Holder(h); end M;
end K;
public class Program
  public static method Main()
    using var c := new Counter();
    using var k := new K();
    k.M(lambda() => c.Hit());
    k.Fire();
    Console.WriteLine(c.N);
  end Main;
end Program;
