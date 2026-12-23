//! case: s36_5_0002
//! doc: spec
//! section: 36.5
//! title: an owned call coalesced with throw cannot leave an unmarked instance method return
//! rule: A fresh owned value is rejected at each.
//! cites: 36.4, 37.3
//! expect: reject
//! diagnostic: owned
//! issue: 8193
//! notes: rv-10903-r2 coalthrow_mu
module Conf;
import System;
public class U
  public method MkN(): owned Array<int>? => [1, 2];
  public method FF(): Array<int> => this.MkN() ?? throw new InvalidOperationException("x");
end U;
public class Program
  public static method Main(): int
    using var u := new U();
    using var c := u.FF();
    Console.WriteLine(c.Count);
    return 0;
  end Main;
end Program;
