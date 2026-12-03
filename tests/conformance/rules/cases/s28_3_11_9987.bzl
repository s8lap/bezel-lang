//! case: s28_3_11_9987
//! doc: spec
//! section: 28.3.11
//! title: a fresh class temporary passed to a plain parameter is admitted and the program runs
//! rule: A non-`owned` argument position is a borrowing use whatever the callee's body does with the parameter
//! cites: 28.3, 28.3.11
//! expect: run
//! output: cls-ok
//! notes: Harvested from the #10173 review (rev-m114, class_twin_borrow_param_temp). The class twin of the reported shape. The caller disposes
//!     the unbound owned temporary at the scope end (§28.3.11); the program prints once. Pins admission and the printed line, not the disposal.
module Conf;

public class Box<T>
  protected _t: T;
  public constructor(t: T) _t := t; end constructor;
  public method Get(): T => _t;
end Box;

public class Item
end Item;

public class Program
  public static method Main()
    var b := new Box<Item>(new Item());
    Console.WriteLine("cls-ok");
  end Main;
end Program;
