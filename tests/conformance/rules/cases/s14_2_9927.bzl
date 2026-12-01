//! case: s14_2_9927
//! doc: spec
//! section: 14.2
//! title: a ?. read through a type parameter bound to a user class reaches the class's members
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which
//!   conformance category T belongs to
//! cites: 14.2, 7.5, 12.1
//! expect: run
//! output: 11
//!   -101
//!   11
//!   14
//!   -101
//! issue: 10022
//! notes: Harvested from the #10022 review (rev-c18, probe nullcond_user_class_bound_members, the
//!   class-instantiated lines only; the record-instantiated Q3 lines belong to open #10034). With
//!   `T: Base` the body sees Base's members (14.2) and `e?.M` resolves M as `e.M` does (7.5), so
//!   `e?.Size` and `e?.Twice(3)` compile and run through the bound. Derived
//!   inherits Size from Base.
module Conf;
// trace: Q1<Base>(b) = 5 + 6 = 11. Q1<Base>(null) = -1 + -100 = -101. Q1<Derived>(d) = 5 + 6 = 11.
// trace: Q2<Derived>(d) = Size 5 + Extra 9 = 14. Q2<Derived>(null) = -1 + -100 = -101.

public class Base
  public constructor()
  end constructor;
  public property Size: int => 5;
  public method Twice(n: int): int
    return n * 2;
  end Twice;
end Base;

public class Derived: Base
  public constructor()
  end constructor;
  public property Extra: int => 9;
end Derived;

public class Program
  static method Q1<T>(e: T?): int where T: Base
    return (e?.Size ?? -1) + (e?.Twice(3) ?? -100);
  end Q1;

  static method Q2<T>(e: T?): int where T: Derived
    return (e?.Size ?? -1) + (e?.Extra ?? -100);
  end Q2;

  public static method Main()
    using var b := new Base();
    using var d := new Derived();
    Console.WriteLine(Q1<Base>(b));
    Console.WriteLine(Q1<Base>(null));
    Console.WriteLine(Q1<Derived>(d));
    Console.WriteLine(Q2<Derived>(d));
    Console.WriteLine(Q2<Derived>(null));
  end Main;
end Program;
