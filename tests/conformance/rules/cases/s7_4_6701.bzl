//! case: s7_4_6701
//! doc: spec
//! section: 7.4
//! title: a null test on a parameter does not reach a lambda formed under
//!   it, so its result is nullable
//! rule: so a test on a `var` local or a parameter does not reach a lambda
//!   formed under it, whether or not the body writes the variable
//! cites: 7.4, 14.2, 14.5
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
  public static method Ap<T>(f: () -> T): int where T: IFoo return f().Foo(); end Ap;
end H;
public class Program
  public static method Run(n: int?, d: Dog?, a: Animal?, s: string?)
    if d <> null then Console.WriteLine(H.Ap(lambda() => d)); end if;
  end Run;
  public static method Main()
    Run(3, new Dog("d"), new Animal("a"), "s");
    Run(null, null, null, null);
  end Main;
end Program;
