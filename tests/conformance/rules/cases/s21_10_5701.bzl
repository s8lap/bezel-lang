//! case: s21_10_5701
//! doc: spec
//! section: 21.10
//! title: a class nested in a method-local record that lists an interface converts to it
//! rule: that lists I (or any interface extending I) in its inheritance clause, that inherits from a
//!   class which conforms to I
//! cites: 21.10, 11.6, 14.2, 5.1
//! expect: run
//! stdout: 9
//! notes: Harvested from the rev-m09 review of #9825 (r45-m09-local-record-nested, ACCEPT-W-NOTES).
module Conf;
import System;
// trace: 14.2 rule 1: Sq is a class that lists IShape and declares Area, so it conforms to IShape, and 5.1 converts a class to an interface it implements; 11.6 says a local record's body may contain nested member types, which follow their own rules, so the conversion is the one a nested class in a top-level record has (s11_6_5701). Make returns the Sq as an owned IShape; Area is 9.
public interface IShape
  method Area(): int;
end IShape;

public class Program
  public static method Main(): int
    record LR(K: int)
      private class Sq: IShape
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
