//! case: s14_2_9613
//! doc: spec
//! section: 14.2
//! title: MinOrNull over an enum that declares CompareTo but does not list IComparable is rejected
//! rule: For an interface I and a candidate type T, T **conforms to** I exactly when one of the following holds:
//! cites: 14.2, 10.5, 5.1
//! expect: reject
//! diagnostic: icomparable
//! issue: 9520
//! notes: Harvested from the #9521 review (r43-rev-c210-9521, probe p16; admitting twin l5_1_9610 differs by listing `: IComparable<Prio>`). Conformance is by the inheritance clause (rule 4 requires the enum to LIST the interface); declaring a matching CompareTo without listing it conforms to nothing. Deletion test: without the MinOrNull line the file compiles.
module Conf;

public enum NoIface
  P, Q;
  public method CompareTo(other: NoIface): int => int(other) - int(this);
end NoIface;

public class Program
  public static method Main()
    using var a := new Array<NoIface>(2, NoIface.P);
    var m := a.MinOrNull();
  end Main;
end Program;
