//! case: s21_10_5704
//! doc: spec
//! section: 21.10
//! title: a class two levels deep in a method-local record converts to the interface it lists
//! rule: that lists I (or any interface extending I) in its inheritance clause, that inherits from a
//!   class which conforms to I
//! cites: 21.10, 11.6, 14.2, 5.1
//! expect: run
//! stdout: 7
//! notes: Harvested from the rev-m09 review of #9825 (r45-m09-local-record-nested, ACCEPT-W-NOTES).
module Conf;
import System;
// trace: 11.6 says nested types may themselves contain nested types; Mid.Leaf is a class that lists IShape and declares Area, so it conforms (14.2 rule 1) and converts to IShape (5.1); Area is 7.
public interface IShape
  method Area(): int;
end IShape;

public class Program
  public static method Main(): int
    record LR(K: int)
      public class Mid
        public constructor() end constructor;
        public class Leaf: IShape
          public constructor() end constructor;
          public method Area(): int => 7;
        end Leaf;
      end Mid;
      public method Make(): owned IShape
        return new Mid.Leaf();
      end Make;
    end LR;
    var lr := new LR(1);
    using var s := lr.Make();
    Console.WriteLine(s.Area());
    return 0;
  end Main;
end Program;
