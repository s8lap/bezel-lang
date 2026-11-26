//! case: s14_2_9920
//! doc: spec
//! section: 14.2
//! title: Array<enum?>.Sort() is rejected: a nullable element type does not satisfy the IComparable bound
//! rule: A type-bound constraint — naming a class or interface — implies non-null T.
//! cites: 14.2, 10.5
//! expect: reject
//! diagnostic: icomparable
//! issue: 8652
module Conf;

public enum Prio: IComparable<Prio>
  Low, Medium, High;
  public method CompareTo(other: Prio): int =>
    (if int(this) < int(other) then 1
     elif int(this) > int(other) then -1
     else 0);
end Prio;

public class Program
  public static method Main()
    using var a := new Array<Prio?>(2, null);
    a.Sort();
  end Main;
end Program;
