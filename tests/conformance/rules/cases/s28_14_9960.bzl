//! case: s28_14_9960
//! doc: spec
//! section: 28.14
//! title: a scoped class-typed parameter may be captured through a nested owned reader and a field
//! rule: the callee may store the borrow in a direct non-owned field of the bounding object
//! cites: 28.14
//! expect: run
//! output: 2
module Conf;

public class Counter
  private _n: int := 0;
  public method Hit() _n := _n + 1; end Hit;
  public method HitI(t: int) _n := _n + 1; end HitI;
  public property N: int => _n;
end Counter;
public class Reader
  private _c: Counter;
  public constructor(scoped c: Counter) _c := c; end constructor;
  public method Fire() _c.Hit(); end Fire;
end Reader;
public class Pair
  private owned _r: Reader;
  private _c: Counter;
  public constructor(scoped c: Counter) _r := new Reader(scoped c); _c := c; end constructor;
  public method Fire() _r.Fire(); _c.Hit(); end Fire;
end Pair;
public class Program
  public static method Main()
    using var c := new Counter();
    using var r := new Pair(scoped c);
    r.Fire();
    Console.WriteLine(c.N);
  end Main;
end Program;
