//! case: s21_10_5703
//! doc: spec
//! section: 21.10
//! title: a class nested in a method-local record that does not list the interface does not convert to it
//! rule: that lists I (or any interface extending I) in its inheritance clause, that inherits from a
//!   class which conforms to I
//! cites: 21.10, 11.6, 14.2, 5.1
//! expect: reject
//! diagnostic: not implicitly convertible
//! notes: Harvested from the rev-m09 review of #9825 (r45-m09-local-record-nested, ACCEPT-W-NOTES).
//!   Accepting twin is s21_10_5701.
module Conf;
import System;
// trace: Sq lists no interface and inherits from no class, and Area is not a listing, so by 14.2 rule 1 Sq does not conform to IShape and 5.1 gives no conversion; `return new Sq()` at an owned IShape return is the single error. Accepting twin is s21_10_5701.
public interface IShape
  method Area(): int;
end IShape;

public class Program
  public static method Main(): int
    record LR(K: int)
      private class Sq
        public constructor() end constructor;
        public method Area(): int => 9;
      end Sq;
      public method Make(): owned IShape
        return new Sq();
      end Make;
    end LR;
    var lr := new LR(1);
    using var s := lr.Make();
    Console.WriteLine(s.Area());
    return 0;
  end Main;
end Program;
