//! case: s14_2_8903
//! doc: spec
//! section: 14.2
//! title: nested classes listing a generic interface at int and at their
//!   own parameter conform
//! rule: **T is a class** that lists I (or any interface extending I) in
//!   its inheritance clause
//! cites: 14.2, 11.6, 11.2
//! expect: run
//! output: 3
//!   s
//! issue: 10440
//! notes: Harvested from the rev-m17 review (corpus-candidates,
//!   nested_generic_class_conforms_to_generic_interface). Admitting control
//!   for the nested-type conformance walk added by the fixes of #10434 and
//!   #10440 (on r30-c1): a nested type that conforms must still be
//!   admitted. The reviewer's fixture nested the generic class inside a
//!   generic outer class; this one uses a non-generic outer class so that
//!   section 11.6's enclosing-type-parameter rules are not involved.
module Conf;
// trace: Fixed lists IGet<int> and declares Get(): int, so it conforms. Cell<U> lists IGet<U> at its own parameter and declares Get(): U, which equals the interface's return type under the substitution U, so Cell<string> conforms. f.Get() = 3, c.Get() = "s". Output 3 then s.

public interface IGet<T>
  method Get(): T;
end IGet;

public class Outer
  public class Fixed: IGet<int>
    public constructor() end constructor;
    public method Get(): int => 3;
  end Fixed;
  public class Cell<U>: IGet<U>
    private v: U;
    public constructor(x: U)
      this.v := x;
    end constructor;
    public method Get(): U => v;
  end Cell;
end Outer;

public class Program
  public static method Main()
    using var f := new Outer.Fixed();
    using var c := new Outer.Cell<string>("s");
    Console.WriteLine(f.Get().ToString());
    Console.WriteLine(c.Get());
  end Main;
end Program;
