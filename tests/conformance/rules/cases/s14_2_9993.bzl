//! case: s14_2_9993
//! doc: spec
//! section: 14.2
//! title: Array of an open type parameter at a user bound is rejected (rule 6 covers a bare parameter only)
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2
//! expect: reject
//! diagnostic: constraint
//! issue: 10125
//! notes: Harvested from rev-m76 (c5). Twin: s14_2_9992 (bare parameter admitted).
module Conf;
// trace: Array<U> is a built-in generic, not a bare type parameter, so rule 6 does not apply and no other rule makes it conform to IFoo; `this.G<Array<U>>()` is the single error.
public interface IFoo
  method Id(): int;
end IFoo;
public class Util
  public method G<T>(): int where T: IFoo
    return 0;
  end G;
  public method H<U>(): int
    return this.G<Array<U>>();
  end H;
end Util;
public class Program
  public static method Main(): int
    using var u := new Util();
    return u.H<int>();
  end Main;
end Program;
