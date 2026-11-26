//! case: s10_5_9920
//! doc: spec
//! section: 10.5
//! title: Array<enum>.Sort() is rejected when the enum does not implement IComparable
//! rule: An enum has no intrinsic ordering.
//! cites: 10.5, 14.2
//! expect: reject
//! diagnostic: icomparable
//! issue: 8652
module Conf;

public enum Prio
  Low, Medium, High;
end Prio;

public class Program
  public static method Main()
    using var a := new Array<Prio>(3, Prio.Low);
    a[0] := Prio.Low;
    a[1] := Prio.High;
    a[2] := Prio.Medium;
    a.Sort();
  end Main;
end Program;
