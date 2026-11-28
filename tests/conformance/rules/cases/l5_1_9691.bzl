//! case: l5_1_9691
//! doc: stdlib
//! section: 5.1
//! title: Sum of a lazy Select-Where chain of Money folds the survivors and an empty one is Zero
//! rule: public method Sum(): owned T;
//! cites: 5.1, 2.19, 14.2
//! expect: run
//! output: 60
//!   0
//! issue: 9796
//! notes: Harvested from the #9796 review (r43-rev-c233-9796, probes p1_select_chain and p2_empty_lazy). Sum()
//!   folds T.Zero() with `+` (stdlib 2.19), so an empty sequence sums to Zero(), Money(0). Trace over [1,
//!   2, 4]: Select x*10 is 10, 20, 40; Where Cents > 10 keeps 20, 40; sum 60. Where Cents > 100 keeps
//!   nothing, so the sum is Zero(), whose Cents is 0.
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
    var s := a.Select(lambda(x) => new Money(x.Cents * 10)).Where(lambda(x) => x.Cents > 10).Sum();
    Console.WriteLine(s.Cents);
    var z := a.Where(lambda(x) => x.Cents > 100).Sum();
    Console.WriteLine(z.Cents);
  end Main;
end Program;
