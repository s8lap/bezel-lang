//! case: s14_2_6712
//! doc: spec
//! section: 14.2
//! title: a nullable mutable-field read is not narrowed, so its inferred T
//!   fails an interface bound
//! rule: a class or interface bound admits only non-nullable substitutions,
//!   as `where T: class` does
//! cites: 14.2, 14.5, 7.4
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
public class Hold
  public S: string?;
  public constructor(s: string?) S := s; end constructor;
end Hold;
public class H
  public static method F<T>(x: T): int where T: IComparable<T> return 1; end F;
end H;
public class Program
  public static method Run(n: int?, d: Dog?, a: Animal?, s: string?)
    using var h := new Hold(s);
    if h.S <> null then Console.WriteLine(H.F(h.S)); end if;
  end Run;
  public static method Main()
    Run(3, new Dog("d"), new Animal("a"), "s");
    Run(null, null, null, null);
  end Main;
end Program;
