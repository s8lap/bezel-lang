//! case: l2_8_8452
//! doc: stdlib
//! section: 2.8
//! title: a primitive or string is admitted at a method bound spelled with its own type, explicit and inferred
//! rule: The stdlib's primitives and `string` conform to `IComparable<T>`/`IEquatable<T>` at their own type only
//! cites: 2.9, 14.2
//! expect: run
//! output: True
//!   True
//!   True
//!   True
//!   True
//!   True
//!   True
//!   True
//!   False
//!   True
//!   True
//!   True
//!   5
//! issue: 10486
//! notes: Harvested from the rev-m41 and r45-m41-prim-bound reviews. Admitting control for the refusal cases of this batch. Console.WriteLine of a bool prints True or False (spec 8.5).
module Conf;
// trace: Lt<T> = a.CompareTo(b) < 0 at (1,2) int, (1,2) long, (1.0,2.0) double, ("a","b") string, ('a','b') char and inferred (1,2): each first operand orders before the second, True x6. Same<T> = a.Equals(b): (true,true) True, (3,3) True, ("x","y") False. Two<T,U> = a.CompareTo(b) < 0 with T=U: (1,2) int True, inferred (1,2) True, ("a","b") string True. Wrap2<int,int> builds Pair<T,U> and returns its field 5.
public class Pair<T, U> where T: IComparable<U>
  public x: int;
  public constructor(v: int)
    this.x := v;
  end constructor;
end Pair;
public static class H
  public static method Lt<T>(a: T, b: T): bool where T: IComparable<T>
    return a.CompareTo(b) < 0;
  end Lt;
  public static method Same<T>(a: T, b: T): bool where T: IEquatable<T>
    return a.Equals(b);
  end Same;
  public static method Two<T, U>(a: T, b: U): bool where T: IComparable<U>
    return a.CompareTo(b) < 0;
  end Two;
  public static method Wrap2<T, U>(): int where T: IComparable<U>
    var p := new Pair<T, U>(5);
    return p.x;
  end Wrap2;
end H;
public class Program
  public static method Main()
    Console.WriteLine(H.Lt<int>(1, 2));
    Console.WriteLine(H.Lt<long>(1l, 2l));
    Console.WriteLine(H.Lt<double>(1.0, 2.0));
    Console.WriteLine(H.Lt<string>("a", "b"));
    Console.WriteLine(H.Lt<char>('a', 'b'));
    Console.WriteLine(H.Lt(1, 2));
    Console.WriteLine(H.Same<bool>(true, true));
    Console.WriteLine(H.Same(3, 3));
    Console.WriteLine(H.Same("x", "y"));
    Console.WriteLine(H.Two<int, int>(1, 2));
    Console.WriteLine(H.Two(1, 2));
    Console.WriteLine(H.Two<string, string>("a", "b"));
    Console.WriteLine(H.Wrap2<int, int>());
  end Main;
end Program;
