//! case: l5_1_9693
//! doc: stdlib
//! section: 5.1
//! title: Sum() over a lazy Where of an Array of Money? is refused
//! rule: public extension IEnumerable<T> where T: INumber<T>
//! cites: 5.1, 14.2
//! expect: reject
//! diagnostic: INumber
//! issue: 9796
//! notes: Harvested from the #9796 review (r43-rev-c233-9796, probe p4_nullable_elem). The element type is the
//!   nullable Money?, which is not Money: the constraint `where T: INumber<T>` is satisfied only by non-
//!   nullable types (14.2), so the no-selector Sum is refused. The fix's new record typing must not fire
//!   here. Admitting twin: l5_1_9690 (Money).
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
    n.Add(new Money(1));
    var s := n.Where(lambda(x) => true).Sum();
  end Main;
end Program;
