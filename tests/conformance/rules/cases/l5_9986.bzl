//! case: l5_9986
//! doc: stdlib
//! section: 5
//! title: Max and Min over an enum that conforms through an interface extending IComparable use its
//!   CompareTo
//! rule: public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 14.2, 10.5
//! expect: run
//! output: 2
//!   0
//! notes: Harvested from the #9471 review (r43-rev-m211-9471, probe d_ext_iface; accepting twin of
//!   l5_9982). The enum Ord lists IOrd, an interface that extends IComparable<Ord>, and declares the
//!   matching CompareTo, so it conforms to IComparable<Ord> (14.2 rule 4). Over [Y, Z, X] with the
//!   ascending CompareTo, Max by identity selector is Z (2) and Min is X (0).
module Conf;

public interface IOrd: IComparable<Ord>
end IOrd;

public enum Ord: IOrd
  X, Y, Z;

  public method CompareTo(other: Ord): int => int(this) - int(other);
end Ord;

public class Program
  public static method Main()
    var lv := new Array<Ord>();
    lv.Add(Ord.Y);
    lv.Add(Ord.Z);
    lv.Add(Ord.X);
    Console.WriteLine(int(lv.Max(lambda(x) => x)));
    Console.WriteLine(int(lv.Min()));
  end Main;
end Program;
