//! case: s14_2_8817
//! doc: spec
//! section: 14.2
//! title: a generic class whose base instantiation uses its own parameter
//!   satisfies a concrete bound
//! rule: `where T: IFoo` admits exactly the substitutions for which T
//!   conforms to `IFoo` per the rule above
//! cites: 14.2, 14.1
//! expect: run
//! stdout: 0
//! issue: 10079
//! notes: Harvested from the rev-m14 review (corpus-candidates, c01).
//!   Hand-close pin for #8754. The fixture avoids a stored fresh
//!   temporary: the interface member takes a parameter instead of
//!   returning one.
module Conf;
// trace: Foo<Num> lists IBox<U> with U := Num, so it conforms to IBox<Num> (class rule 1 of the conformance list). The bound S: IBox<Num> at S := Foo<Num> is therefore admitted, and W returns 0.

public interface IBox<T>
  method Put(x: T);
end IBox;

public class Num: IBox<Num>
  public method Put(x: Num)
  end Put;
end Num;

public class Foo<U>: IBox<U>
  public method Put(x: U)
  end Put;
end Foo;

public class P
  public static method W<S>(a: S): int where S: IBox<Num>
    return 0;
  end W;
end P;

public class Program
  public static method Main()
    Console.WriteLine(P.W<Foo<Num>>(new Foo<Num>()).ToString());
  end Main;
end Program;
