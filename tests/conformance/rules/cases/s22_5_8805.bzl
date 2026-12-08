//! case: s22_5_8805
//! doc: spec
//! section: 22.5
//! title: a class instance default at an interface-typed parameter is
//!   admitted
//! rule: A default-value expression must be type-compatible with the
//!   parameter's declared type
//! cites: 22.5, 5.1
//! expect: run
//! stdout: 1
//! issue: 10453
//! notes: Harvested from the rev-m23-m24 review (corpus-candidates,
//!   m24_admit_param_iface).
module Conf;
// trace: Impl lists IFoo, so an Impl converts to IFoo (5.1) and the default is type-compatible. Impl has no destructor or owned field, so the fresh default on a plain parameter is a trivial-dispose producer (22.5 Defaults and modifiers). h.F() omits z and returns Impl.Foo() = 1.

public interface IFoo
  method Foo(): int;
end IFoo;
public class Impl: IFoo
  public method Foo(): int
    return 1;
  end Foo;
end Impl;
public class H
  public method F(z: IFoo := new Impl()): int
    return z.Foo();
  end F;
end H;
public class Program
  public static method Main()
    var h := new H();
    Console.WriteLine(h.F().ToString());
  end Main;
end Program;
