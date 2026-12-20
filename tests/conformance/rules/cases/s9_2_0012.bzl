//! case: s9_2_0012
//! doc: spec
//! section: 9.2
//! title: a record's declared own-typed Equals answers an Object-typed argument through the slot
//! rule: The error is per member: a declared own-typed `Equals`, the record's
//!   one `Equals` and its `Object` slot, answers every `.Equals` call,
//!   directly at a `T`-typed argument and through the slot at any other.
//!   Through the slot the member runs only on a `T` payload and any other
//!   argument, `null` included, compares unequal without the body running.
//!   Money's homogeneous `=`/`<>` overloads disqualify it from
//!   auto-hashable, and its declared `Equals(Money)` is the member every
//!   `.Equals` call reaches, so the `Object?`-argument call is admitted.
//! cites: 9.2, 8.3, 25.2
//! issue: 10619
//! notes: Re-authored for v0.336's equality rewrite (proposal 0176): the case
//!   used to reject the Object?-argument call as reaching an undeclared
//!   Equals(Object?), a member a value kind may no longer declare (§9.2).
//! expect: run
//! output: True
//!   False
//!   False
//!   False
module Conf;

public record Money
  public readonly property Amount: int;

  public constructor(amount: int)
    Amount := amount;
  end constructor;

  public static method operator =(a: Money, b: Money): bool => a.Amount = b.Amount;
  public static method operator <>(a: Money, b: Money): bool => a.Amount <> b.Amount;
  public method Equals(other: Money): bool => Amount = other.Amount;
  public override method GetHashCode(): int => Amount;
end Money;

public class Program
  public static method CallsEquals(a: Money, other: Object?): bool => a.Equals(other);

  public static method Main()
    var a := new Money(5);
    Console.WriteLine(CallsEquals(a, new Money(5)));
    Console.WriteLine(CallsEquals(a, new Money(6)));
    Console.WriteLine(CallsEquals(a, 5));
    Console.WriteLine(CallsEquals(a, null));
  end Main;
end Program;
