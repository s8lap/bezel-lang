//! case: s28_14_9951
//! doc: spec
//! section: 28.14
//! title: an alias of an iterable return is a frame, so it keeps no forwarded callback
//! rule: no forward in its body is severed by the returned object
//! cites: 28.14, 28.3
//! expect: reject
//! diagnostic: scoped
module Conf;

import System.Collections;

type Seq := IEnumerable<int>;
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
  public static method N(scoped h: () -> ()): owned IEnumerable<int> h(); yield return 1; end N;
  public static method Z(scoped h: () -> ()): owned Seq => K.N(h);
end K;
public class Program
  public static method Main()
    Console.WriteLine("done");
  end Main;
end Program;
