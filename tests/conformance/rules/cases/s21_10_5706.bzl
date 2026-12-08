//! case: s21_10_5706
//! doc: spec
//! section: 21.10
//! title: a class nested in a method-local record that lists IGet<int> does not convert to IGet<string>
//! rule: that lists I (or any interface extending I) in its inheritance clause, that inherits from a
//!   class which conforms to I
//! cites: 21.10, 11.6, 14.2, 5.1
//! expect: reject
//! diagnostic: not implicitly convertible
//! notes: Harvested from the rev-m09 review of #9825 (r45-m09-local-record-nested, ACCEPT-W-NOTES).
//!   Accepting twin is s21_10_5705.
module Conf;
import System;
// trace: Impl lists IGet<int> only; IGet<string> is a different instantiation, which Impl neither lists nor inherits, so it does not conform to IGet<string> (14.2 rule 1) and 5.1 gives no conversion; the owned IGet<string> return is the single error. Accepting twin is s21_10_5705.
public interface IGet<T>
  method Get(): T;
end IGet;

public class Program
  public static method Main(): int
    record LR(K: int)
      public class Impl: IGet<int>
        public constructor() end constructor;
        public method Get(): int => 11;
      end Impl;
      public method Make(): owned IGet<string>
        return new Impl();
      end Make;
    end LR;
    var lr := new LR(1);
    using var s := lr.Make();
    Console.WriteLine(s.Get());
    return 0;
  end Main;
end Program;
