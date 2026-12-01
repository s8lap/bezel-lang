//! case: l4_19_9905
//! doc: stdlib
//! section: 4.19
//! title: FrozenArray<Dog> over a class element type is rejected
//! rule: `T` is restricted by the compiler to **sendable value types and `string`**
//! cites: 4.19, 30.14
//! expect: reject
//! diagnostic: sendable
//! issue: 9238
//! notes: A class is not a value type; the stdlib text of this section says class elements are a designed
//!   future extension. Accepting twin: the next case, a generic value record. Harvested from the
//!   #9238 review (rev-m04m05m10, probe m10_reject_i01).
module Conf;

public class Dog
end Dog;

public class Program
  public static method Main()
    using var a: Array<Dog> := [new Dog()];
    using var z := FrozenArray<Dog>.From(a);
    Console.WriteLine(z.Length);
  end Main;
end Program;
