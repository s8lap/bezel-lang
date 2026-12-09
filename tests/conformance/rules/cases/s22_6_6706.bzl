//! case: s22_6_6706
//! doc: spec
//! section: 22.6
//! title: a narrowed int? is a non-nullable int at an inferred IComparable
//!   bound
//! rule: has narrowed non-null is of its non-nullable type
//! cites: 22.6, 14.2, 14.5, 7.4
//! expect: run
//! output: 1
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
  public static method F<T>(x: T): int where T: IComparable<T> return 1; end F;
end H;
public class Program
  public static method Run(n: int?, d: Dog?, a: Animal?, s: string?)
    if n <> null then Console.WriteLine(H.F(n)); end if;
  end Run;
  public static method Main()
    Run(3, new Dog("d"), new Animal("a"), "s");
    Run(null, null, null, null);
  end Main;
end Program;
