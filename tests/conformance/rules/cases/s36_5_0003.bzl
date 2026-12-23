//! case: s36_5_0003
//! doc: spec
//! section: 36.5
//! title: PopLast on an owning collection cannot leave an unmarked instance method return
//! rule: A fresh owned value is rejected at each.
//! cites: 36.4, 37.3
//! expect: reject
//! diagnostic: owned
//! issue: 8193
//! notes: rv-10903-r2 popArr_mu
module Conf;
import System;
import System.Collections.Generic;
public class U
  private owned _oa: OwningArray<Array<int>> := new OwningArray<Array<int>>();
  public method FF(): Array<int> => this._oa.PopLast();
end U;
public class Program
  public static method Main(): int
    using var u := new U();
    using var c := u.FF();
    Console.WriteLine(c.Count);
    return 0;
  end Main;
end Program;
