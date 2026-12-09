//! case: s14_2_6727
//! doc: spec
//! section: 14.2
//! title: IComparable and IEquatable bounds are satisfied by int, string
//!   and a record that lists IComparable
//! rule: so `int` conforms to `IComparable<int>`/`IEquatable<int>` through
//!   the `Int32` declaration exactly as clause 2 reads for records
//! cites: 14.2
//! expect: run
//! output: True
//!   True
//!   7
//!   True
//!   False
//! notes: Harvested from the rev-m30 review (#10457, #10458).
module M;
public record Pt(x: int): IComparable<Pt>
  public method CompareTo(other: Pt): int
    return x - other.x;
  end CompareTo;
end Pt;
public class Prog
  static method Cmp<E>(a: E, b: E): int where E: IComparable<E>
    return a.CompareTo(b);
  end Cmp;
  static method Eq<E>(a: E, b: E): bool where E: IEquatable<E>
    return a.Equals(b);
  end Eq;
  public static method Main()
    Console.WriteLine(Cmp<int>(3, 5) < 0);
    Console.WriteLine(Cmp<string>("b", "a") > 0);
    Console.WriteLine(Cmp<Pt>(new Pt(9), new Pt(2)));
    Console.WriteLine(Eq<int>(4, 4));
    Console.WriteLine(Eq<string>("a", "b"));
  end Main;
end Prog;
