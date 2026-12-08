//! case: s21_10_5705
//! doc: spec
//! section: 21.10
//! title: a class nested in a method-local record that lists IGet<int> converts to IGet<int>
//! rule: that lists I (or any interface extending I) in its inheritance clause, that inherits from a
//!   class which conforms to I
//! cites: 21.10, 11.6, 14.2, 5.1
//! expect: run
//! stdout: 11
//! notes: Harvested from the rev-m09 review of #9825 (r45-m09-local-record-nested, ACCEPT-W-NOTES).
module Conf;
import System;
// trace: Impl lists IGet<int> and declares Get(): int, so it conforms to IGet<int> (14.2 rule 1) and converts to it (5.1); Get is 11.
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
      public method Make(): owned IGet<int>
        return new Impl();
      end Make;
    end LR;
    var lr := new LR(1);
    using var s := lr.Make();
    Console.WriteLine(s.Get());
    return 0;
  end Main;
end Program;
