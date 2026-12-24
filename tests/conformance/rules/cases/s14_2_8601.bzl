//! case: s14_2_8601
//! doc: spec
//! section: 14.2
//! title: an inherited implementation whose restated set equals the interface method's matches it
//! rule: A method that a class inherits from a base class and that satisfies an
//!   interface method of the class inherits nothing from the interface: it
//!   matches (§11.2) only when its constraint set is equivalent to the
//!   interface method's.
//! cites: 14.2, 11.2
//! expect: run
//! output: 5
//! notes: rvm-8737 review, probes/x07c_local_iface_imported_base_differs (the
//!   admitting twin: the imported base declares `where S: IBox<Num>` and the
//!   local interface's `where S: IBox<T>` is read at IQ<Num> as
//!   `where S: IBox<Num>`, the same set).
module Conf;
interface IBox<T>
  method Tag(): int;
end IBox;
class Num: IBox<Num>
  public constructor()
  end constructor;
  public method Tag(): int => 5;
end Num;
interface IQ<T>
  method Z<S>(a: S): int where S: IBox<T>;
end IQ;
class Base<X>
  public constructor()
  end constructor;
  public virtual method Z<S>(a: S): int where S: IBox<X> => 5;
end Base;
class D: Base<Num>, IQ<Num>
  public constructor()
  end constructor;
end D;
class P
  public static method Main(): int

    var d := new D();
    Console.WriteLine(d.Z(new Num()));
    return 0;
  end Main;
end P;
