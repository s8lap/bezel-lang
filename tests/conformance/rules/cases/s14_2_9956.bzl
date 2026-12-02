//! case: s14_2_9956
//! doc: spec
//! section: 14.2
//! title: a record with same-named overloads of the bound members is dispatched at the bound's signature
//! rule: T's surface includes IFoo's members, regardless of which conformance category T belongs to
//! cites: 14.2, 11.2
//! expect: run
//! output: FalseTrue
//!   -2
//! issue: 10062
//! notes: Harvested by R44 h09 from the c30b review probe; verdict traced from the cited sentence.
module Conf;
// trace: T: IEquatable<T> exposes Equals(T); at T = R the witness is R.Equals(R), not the unrelated R.Equals(int). EqT(a, b): v 3 vs 5 -> False; EqT(a, a) -> True; CmpT(a, b) = R.CompareTo(R) = 3 - 5 = -2 (not the int overload's 99). Output FalseTrue, -2.

public record R(v: int, tag: string): IEquatable<R>, IComparable<R>
  public method Equals(o: int): bool
    return o = v;
  end Equals;
  public method Equals(o: R): bool
    return o.v = v and o.tag = tag;
  end Equals;
  public method GetHashCode(): int
    return v;
  end GetHashCode;
  public method CompareTo(o: int): int
    return 99;
  end CompareTo;
  public method CompareTo(o: R): int
    return v - o.v;
  end CompareTo;
end R;
public class Prog
  static method EqT<T>(a: T, b: T): bool where T: IEquatable<T>
    return a.Equals(b);
  end EqT;
  static method CmpT<T>(a: T, b: T): int where T: IComparable<T>
    return a.CompareTo(b);
  end CmpT;
  public static method Main(): int
    var a := new R(3, "a");
    var b := new R(5, "a");
    Console.WriteLine(EqT<R>(a, b).ToString() + EqT<R>(a, a).ToString());
    Console.WriteLine(CmpT<R>(a, b));
    return 0;
  end Main;
end Prog;
