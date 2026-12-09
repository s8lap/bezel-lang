//! case: s22_5_6708
//! doc: spec
//! section: 22.5
//! title: a nested generic class primary-constructor parameter defaults to
//!   default(U) at an int instantiation
//! rule: be a literal, constant, or `default(T)`;
//! cites: 17.11, 22.5, 22.10
//! expect: run
//! output: 3
//! notes: Harvested from the rev-m32 review (#10470).
module Conf;
public class Outer
  public class Inner<U>(x: U, z: U := default(U))
    public method X(): U
      return x;
    end X;
  end Inner;
end Outer;
public class Program
  public static method Main(): int
    var i := new Outer.Inner<int>(3);
    Console.WriteLine(i.X());
    return 0;
  end Main;
end Program;
