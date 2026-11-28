//! case: l5_1_9690
//! doc: stdlib
//! section: 5.1
//! title: the no-selector Sum of a Money sequence is a Money whose members are readable in an expression
//! rule: public method Sum(): owned T;
//! cites: 5.1, 2.19, 14.2
//! expect: run
//! output: 8
//!   14
//!   6
//! issue: 9796
//! notes: Harvested from the #9796 review (r43-rev-c233-9796, probe p3_expr_use). Sum() is `owned T` for an
//!   INumber<T> element, so over Money it is a Money and `.Cents` reads its component. Both receivers are
//!   covered: the lazy Where result and an IEnumerable<Money>. Trace over [1, 2, 4]: lazy
//!   Where(true).Sum() = 7, +1 = 8; e.Sum() = 7, *2 = 14; e.Where(Cents > 1).Sum() = 2 + 4 = 6.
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
    var a := new Array<Money>();
    a.Add(new Money(1));
    a.Add(new Money(2));
    a.Add(new Money(4));
    var e: IEnumerable<Money> := a;
    Console.WriteLine(a.Where(lambda(x) => true).Sum().Cents + 1);
    Console.WriteLine(e.Sum().Cents * 2);
    Console.WriteLine(e.Where(lambda(x) => x.Cents > 1).Sum().Cents);
  end Main;
end Program;
