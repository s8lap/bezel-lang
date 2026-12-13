//! case: s14_1_9701
//! doc: spec
//! section: 14.1
//! title: a generic class's own member yields the instantiated parameter's type
//! rule: An **instantiation** of a generic declaration is the constructed type or constructed member
//!   obtained by substituting type arguments for its type parameters
//! cites: 14.1, 28.3
//! expect: run
//! stdout: hi
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe U3_this_read_in_generic_class).
module Conf;
// trace: `new Box<string>("hi")` forms the instantiation Box<string>: substituting string for the type parameter makes `Get` a method returning `string` (14.1). The read `b.Get()` therefore has type `string` and yields the value the constructor stored, `hi`. The binding `b` owns the box and the `using` discharges it at scope end (28.3).
public class Box<T>
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method Get(): T
    return _v;
  end Get;
end Box;
public class Program
  public static method Main(): int
    using var b := new Box<string>("hi");
    Console.WriteLine(b.Get());
    return 0;
  end Main;
end Program;
