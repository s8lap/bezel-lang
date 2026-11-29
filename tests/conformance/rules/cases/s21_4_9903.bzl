//! case: s21_4_9903
//! doc: spec
//! section: 21.4
//! title: a base-class element into a derived-class annotation is rejected
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1
//! expect: reject
//! diagnostic: implicitly convertible
//! issue: 9924
module Conf;
// trace: Array<Base> yields Base; class conversion goes only to a base class, never down to Derived (§5.1
// trace: reference conversions)

public interface IShape
  method Id(): int;
end IShape;
public class Base: IShape
  public constructor() end constructor;
  public method Id(): int return 1; end Id;
end Base;
public class Derived: Base
  public constructor() base(); end constructor;
end Derived;
public class Program
  public static method Main()
    using var b := new Base();
    var a := new Array<Base>();
    a.Add(b);
    for var x: Derived in a do
      Console.WriteLine(x.Id());
    end;
  end Main;
end Program;
