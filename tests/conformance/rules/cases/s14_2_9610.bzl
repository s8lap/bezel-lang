//! case: s14_2_9610
//! doc: spec
//! section: 14.2
//! title: MinOrNull over an Array of an enum that lists no IComparable is rejected
//! rule: For an interface I and a candidate type T, T **conforms to** I exactly when one of the following holds:
//! cites: 14.2, 10.5, 5.1
//! expect: reject
//! diagnostic: icomparable
//! issue: 9520
//! notes: Harvested from the #9521 review (r43-rev-c210-9521, probe p02; admitting twin l5_1_9610). stdlib 5.1 declares MinOrNull in the block `where T: IComparable<T>`; Plain lists no interface, so it conforms to none (10.5: an enum has no intrinsic ordering and states an order by implementing IComparable<E>). Deletion test: without the MinOrNull line the file compiles.
module Conf;

public enum Plain
  A, B, C;
end Plain;

public class Program
  public static method Main()
    using var a := new Array<Plain>(2, Plain.A);
    var m := a.MinOrNull();
  end Main;
end Program;
