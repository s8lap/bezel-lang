//! case: s14_2_9606
//! doc: spec
//! section: 14.2
//! title: type parameters named Number, Item and Count are ordinary parameters under INumber
//!   bounds
//! rule: a witness is matched by its exact substituted signature ... `where T: IFoo` admits
//!   exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2, 14.1, stdlib 2.19
//! expect: run
//! stdout: 6
//! notes: Harvested from rev-m98 (#10564, 10564_admit_type_param_named_like_a_number). A type
//!   parameter named like a numeric marker must still be treated as a type parameter, not a
//!   built-in name.
module Conf;
// trace: F(1) T:=int gives INumber<int> ok, returns 1; F(2L) gives 1; G(1, 2) Item:=int
//   Count:=int, INumber<int> ok, returns 2; G(1.5, 2.5) double double ok, returns 2. Sum 1 + 1
//   + 2 + 2 = 6.
public static class H
  public static method F<Number>(a: Number): int where Number: INumber<Number>
    return 1;
  end F;
  public static method G<Item, Count>(a: Item, b: Count): int where Item: INumber<Count> where Count: INumber<Count>
    return 2;
  end G;
end H;
public class Program
  public static method Main()
    Console.WriteLine(H.F(1) + H.F(2L) + H.G(1, 2) + H.G(1.5, 2.5));
  end Main;
end Program;
