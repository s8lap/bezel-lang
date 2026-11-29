//! case: s21_4_9913
//! doc: spec
//! section: 21.4
//! title: a derived-class element converts to an interface annotation
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1
//! expect: run
//! stdout: 1
module Conf;
// trace: Array<Derived> yields Derived; a class converts to an interface it implements through its base
// trace: (§5.1 reference conversions)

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
    using var d := new Derived();
    var a := new Array<Derived>();
    a.Add(d);
    var n := 0;
    for var x: IShape in a do
      n := n + x.Id();
    end;
    Console.WriteLine(n);
  end Main;
end Program;
