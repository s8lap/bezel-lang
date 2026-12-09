//! case: s14_2_6701
//! doc: spec
//! section: 14.2
//! title: an unconstrained T admits a nullable inferred type argument
//! rule: Any type, nullable or not. T is treated conservatively as possibly
//!   nullable.
//! cites: 14.2, 14.5
//! expect: run
//! output: 1
//!   1
//!   1
//!   1
//!   1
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
  public static method Map<T>(v: T, w: int): int return w; end Map;
end H;
public class Program
  public static method Run(n: int?, d: Dog?, a: Animal?, s: string?)
    Console.WriteLine(H.Map(n, 1)); Console.WriteLine(H.Map(d, 1)); Console.WriteLine(H.Map(s, 1));
  end Run;
  public static method Main()
    Run(3, new Dog("d"), new Animal("a"), "s");
    Run(null, null, null, null);
  end Main;
end Program;
