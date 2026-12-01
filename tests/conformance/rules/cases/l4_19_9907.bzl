//! case: l4_19_9907
//! doc: stdlib
//! section: 4.19
//! title: a generic holder of FrozenArray<T> instantiated at a class is rejected at the instantiation
//! rule: `T` is restricted by the compiler to **sendable value types and `string`**
//! cites: 4.19, 3.6, 14.1
//! expect: reject
//! diagnostic: sendable
//! issue: 9238
//! notes: §3.6 rule 2: a requirement carried by a type parameter's use is decided at the instantiation,
//!   here Holder<Dog>. Accepting twin: the next case instantiates Holder at int. Harvested from the
//!   #9238 review (rev-m04m05m10, probe m10_reject_g02).
module Conf;

public class Dog
end Dog;

public class Holder<T>
  public owned items: FrozenArray<T>;
  public constructor(a: Array<T>)
    items := FrozenArray<T>.From(a);
  end constructor;
end Holder;

public class Program
  public static method Main()
    using var a: Array<Dog> := [new Dog()];
    using var h := new Holder<Dog>(a);
  end Main;
end Program;
