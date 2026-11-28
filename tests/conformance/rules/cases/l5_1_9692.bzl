//! case: l5_1_9692
//! doc: stdlib
//! section: 5.1
//! title: the Money sum cannot initialise an int
//! rule: public method Sum(): owned T;
//! cites: 5.1, 2.19
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 9796
//! notes: Harvested from the #9796 review (r43-rev-c233-9796, probe p10_str_mixed, the `var u: int` line
//!   alone). Sum() over Money is `owned T` = Money (not int), and a record is not implicitly convertible
//!   to int. The old compiler typed the lazy Sum as int; this row pins that the result is the record.
//!   Deletion test: the `var t: Money` line in the same program form compiles (l5_1_9690 reads the result
//!   as a Money).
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
    var u: int := a.Where(lambda(x) => true).Sum();
    Console.WriteLine(u);
  end Main;
end Program;
