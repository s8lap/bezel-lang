//! case: l5_1_9694
//! doc: stdlib
//! section: 5.1
//! title: Sum() over an IEnumerable of Money? is refused
//! rule: public extension IEnumerable<T> where T: INumber<T>
//! cites: 5.1, 14.2
//! expect: reject
//! diagnostic: INumber
//! issue: 9796
//! notes: Harvested from the #9796 review (r43-rev-c233-9796, probe p5_nullable_vtable). The vtable-backed
//!   receiver form of l5_1_9693: an IEnumerable<Money?> is the same nullable element type, so Sum() is
//!   refused on it too. Admitting twin: l5_1_9690.
module Conf;

public record Money(Cents: int): INumber<Money>
  public static method Zero(): Money => new Money(0);
  public static method One(): Money => new Money(1);
  public static method operator +(a: Money, b: Money): Money => new Money(a.Cents + b.Cents);
  public static method operator -(a: Money, b: Money): Money => new Money(a.Cents - b.Cents);
  public static method operator *(a: Money, b: Money): Money => new Money(a.Cents * b.Cents);
  public static method operator /(a: Money, b: Money): Money => new Money(a.Cents / b.Cents);
  public static method operator <(a: Money, b: Money): bool => a.Cents < b.Cents;
  public static method operator >(a: Money, b: Money): bool => a.Cents > b.Cents;
  public static method operator <=(a: Money, b: Money): bool => a.Cents <= b.Cents;
  public static method operator >=(a: Money, b: Money): bool => a.Cents >= b.Cents;
end Money;

public class Program
  public static method Main()
    var n := new Array<Money?>();
    var e: IEnumerable<Money?> := n;
    var s := e.Sum();
  end Main;
end Program;
