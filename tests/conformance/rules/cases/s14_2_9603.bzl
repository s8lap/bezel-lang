//! case: s14_2_9603
//! doc: spec
//! section: 14.2
//! title: a dependent bound INumber<U> admits int at U := int and at U := Int32
//! rule: a witness is matched by its exact substituted signature ... `where T: IFoo` admits
//!   exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2, 11.8, 3.4, stdlib 2.19
//! expect: run
//! output: 1
//!   1
//! notes: Harvested from rev-m98 (#10564, 10564_admit_dependent_bound_same_type). Admitting twin
//!   of the dependent-bound reject case; U is constrained by INumber<U>.
module Conf;
// trace: F(1, 2): T := int, U := int, so the bound is INumber<int>, which int satisfies; returns
//   1, prints 1. F<int, Int32>(1, 2): Int32 is the same type as int (keyword and PascalCase
//   forms name one type, section 3.4), so the same substitution, prints 1. Output two lines, 1
//   and 1.
public static class H
  public static method F<T, U>(a: T, b: U): int where T: INumber<U> where U: INumber<U>
    return 1;
  end F;
end H;
public class Program
  public static method Main()
    Console.WriteLine(H.F(1, 2));
    Console.WriteLine(H.F<int, Int32>(1, 2));
  end Main;
end Program;
