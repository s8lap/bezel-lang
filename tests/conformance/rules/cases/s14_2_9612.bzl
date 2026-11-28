//! case: s14_2_9612
//! doc: spec
//! section: 14.2
//! title: MinOrNull over an Array of a byte-backed enum that lists no IComparable is rejected
//! rule: For an interface I and a candidate type T, T **conforms to** I exactly when one of the following holds:
//! cites: 14.2, 10.5, 5.1
//! expect: reject
//! diagnostic: icomparable
//! issue: 9520
//! notes: Harvested from the #9521 review (r43-rev-c210-9521, probe p09; admitting twin l5_1_9611). A backing type (byte) is not a conformance: the enum lists no interface, so it conforms to IComparable<U8> under none of the numbered rules. Deletion test: without the MinOrNull line the file compiles.
module Conf;

public enum U8: byte
  X, Y, Z;
end U8;

public class Program
  public static method Main()
    using var a := new Array<U8>(3, U8.X);
    var m := a.MinOrNull();
  end Main;
end Program;
