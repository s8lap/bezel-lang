//! case: s14_2_6704
//! doc: spec
//! section: 14.2
//! title: an inferred nullable type argument Animal? does not satisfy
//!   `where T: class`
//! rule: Non-nullable reference types only — classes (including `Array<T>`,
//!   `OwningArray<T>`, and other heap collection types), interfaces,
//!   `string`, function types.
//! cites: 14.2, 14.5
//! expect: reject
//! diagnostic: constraint
//! issue: 8703
//! notes: Harvested from the rev-m12-ff1 review (#8703, narrow #10449). One
//!   error site; the accepting twin differs only at that site.
module P;
public class Animal
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Animal;
public interface IFoo
  method Foo(): int;
end IFoo;
public interface IBar
  method Bar(): int;
end IBar;
public class Dog: IFoo, IBar
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
  public method Foo(): int return 7; end Foo;
  public method Bar(): int return 8; end Bar;
end Dog;
public class H
  public static method F<T>(x: T): int where T: class return 1; end F;
end H;
public class Program
  public static method Run(n: int?, d: Dog?, a: Animal?, s: string?)
    Console.WriteLine(H.F(a));
  end Run;
  public static method Main()
    Run(3, new Dog("d"), new Animal("a"), "s");
    Run(null, null, null, null);
  end Main;
end Program;
