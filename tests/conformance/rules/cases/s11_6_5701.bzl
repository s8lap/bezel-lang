//! case: s11_6_5701
//! doc: spec
//! section: 11.6
//! title: a class nested in a top-level record that lists an interface converts to it
//! rule: that lists I (or any interface extending I) in its inheritance clause, that inherits from a
//!   class which conforms to I
//! cites: 14.2, 5.1, 21.10
//! expect: run
//! stdout: 9
//! notes: Harvested from the rev-m09 review of #9825 (r45-m09-local-record-nested, ACCEPT-W-NOTES).
module Conf;
import System;
// trace: the top-level twin of s21_10_5701: Sq lists IShape and declares Area, so it conforms (14.2 rule 1) and converts to IShape (5.1); Area is 9.
public interface IShape
  method Area(): int;
end IShape;

public record TR(K: int)
  private class Sq: IShape
    public constructor() end constructor;
    public method Area(): int => 9;
  end Sq;
  public method Make(): owned IShape
    return new Sq();
  end Make;
end TR;
public class Program
  public static method Main(): int
    var tr := new TR(1);
    using var s := tr.Make();
    Console.WriteLine(s.Area());
    return 0;
  end Main;
end Program;
