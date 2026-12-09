//! case: s27_8_8451
//! doc: spec
//! section: 27.8
//! title: a type alias and the PascalCase name of a primitive are admitted at bounds spelled with them
//! rule: A type alias is a pure synonym — it does not create a new type.
//! cites: 3.4, 14.2
//! expect: run
//! output: 1
//!   1
//!   2
//!   3
//!   3
//!   7
//!   ok
//! issue: 10486
//! notes: Harvested from the rev-m41 and r45-m41-prim-bound reviews. Spec 3.4 makes the PascalCase name interchangeable with the keyword wherever a type is named, and stdlib 2.8 puts int at IComparable<int> only. The alias and the PascalCase spelling both denote int or string, so the own-type bound is met.
module Conf;
// trace: MyInt is int, Name is string, Int32 is int. F<int>(1) and inferred F(2): int conforms to IComparable<MyInt> = IComparable<int>, returns 1 twice. G<string>("a"): string conforms to IEquatable<Name> = IEquatable<string>, returns 2. K<int>(1) and inferred K(1) at IComparable<Int32> = IComparable<int> return 3 twice. Box<int>.Foo<int>(1) at IComparable<T> = IComparable<int> returns 7. W<int> at IComparable<MyInt> constructs. Then ok.
type MyInt := int;
type Name := string;
public class Box<T>
  public method Foo<S>(a: S): int where S: IComparable<T>
    return 7;
  end Foo;
end Box;
public static class H
  public static method F<S>(a: S): int where S: IComparable<MyInt>
    return 1;
  end F;
  public static method G<S>(a: S): int where S: IEquatable<Name>
    return 2;
  end G;
  public static method K<S>(a: S): int where S: IComparable<Int32>
    return 3;
  end K;
end H;
public class W<T> where T: IComparable<MyInt>
end W;
public class Program
  public static method Main()
    Console.WriteLine(H.F<int>(1));
    Console.WriteLine(H.F(2));
    Console.WriteLine(H.G<string>("a"));
    Console.WriteLine(H.K<int>(1));
    Console.WriteLine(H.K(1));
    var b := new Box<int>();
    Console.WriteLine(b.Foo<int>(1));
    var w := new W<int>();
    Console.WriteLine("ok");
  end Main;
end Program;
