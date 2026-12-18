//! case: s14_2_8904
//! doc: spec
//! section: 14.2
//! title: a method reference over a T: IComparable<T> value in a generic class matches the direct
//!   call
//! rule: the body cannot tell whether T was satisfied by a class, a record, an enum, an interface, a
//!   primitive, or another type parameter, and does not need to
//! cites: 14.2, 27.6, 26.5
//! expect: run
//! output: False False True
//!   True True False
//!   True True False
//! notes: Harvested from rev-m56 (#10644): the reference e.CompareTo formed inside a generic class
//!   instance method; the sign of the result is asserted, not its magnitude.
module Conf;

public class Box<T> where T: IComparable<T>
  private _v: T;

  public constructor(v: T)
    _v := v;
  end constructor;

  public method Cmp(o: T): string
    var v: T := _v;
    var f: (T) -> int := v.CompareTo;
    var a := f(o);
    var b := v.CompareTo(o);
    return $"{a < 0} {b < 0} {a = 0}";
  end Cmp;
end Box;

public class Program
  public static method Main(): int
    var b := new Box<Guid>(Guid.Empty);
    Console.WriteLine(b.Cmp(Guid.Empty));
    var d := new Box<DateTime>(new DateTime(2024, 3, 15));
    Console.WriteLine(d.Cmp(new DateTime(2024, 3, 16)));
    var e := new Box<DateOnly>(new DateOnly(2024, 3, 15));
    Console.WriteLine(e.Cmp(new DateOnly(2024, 3, 16)));
    return 0;
  end Main;
end Program;
