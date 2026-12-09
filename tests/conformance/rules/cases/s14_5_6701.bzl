//! case: s14_5_6701
//! doc: spec
//! section: 14.5
//! title: an argument of type Dog? at a `v: T?` formal binds T to Dog, so
//!   an interface bound is met
//! rule: `X?` binds through the nullable wrapping: an argument of type `U?`
//!   binds `X` to `U`
//! cites: 14.5, 14.2
//! expect: run
//! output: 7
//!   0
//! issue: 8703
//! notes: Harvested from the rev-m12-ff1 review (#8703, narrow #10449).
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
  public static method F<T>(v: T?): int where T: IFoo if v = null then return 0; end if; return v.Foo(); end F;
end H;
public class Program
  public static method Run(n: int?, d: Dog?, a: Animal?, s: string?)
    Console.WriteLine(H.F(d));
  end Run;
  public static method Main()
    Run(3, new Dog("d"), new Animal("a"), "s");
    Run(null, null, null, null);
  end Main;
end Program;
