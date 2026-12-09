//! case: s14_2_6702
//! doc: spec
//! section: 14.2
//! title: a non-null source at an `out` call with an interface bound binds
//!   a non-nullable T
//! rule: Non-nullable types conforming to `IFoo`: classes implementing it,
//!   records and enums implementing it, interfaces extending it
//! cites: 14.2, 14.5, 22.3
//! expect: run
//! output: 1
//!   1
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
  public static method Fill<T>(src: T, out r: T): int where T: IFoo r := src; return 1; end Fill;
end H;
public class Program
  public static method Run(n: int?, d: Dog?, a: Animal?, s: string?)
    var dd := new Dog("z");
    var k := H.Fill(dd, out var x);
    Console.WriteLine(k);
  end Run;
  public static method Main()
    Run(3, new Dog("d"), new Animal("a"), "s");
    Run(null, null, null, null);
  end Main;
end Program;
