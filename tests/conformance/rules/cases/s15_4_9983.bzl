//! case: s15_4_9983
//! doc: spec
//! section: 15.4
//! title: a collection literal passed to a plain parameter is materialized and read back
//! rule: the parameter type of a method call
//! cites: 15.4, 28.3.11
//! expect: run
//! output: lit-count=2
//! notes: Harvested from the #10173 review (rev-m114, literal_twin_borrow_param_temp). Trace: the literal has two elements, so Count is 2.
module Conf;

public class Box<T>
  protected _t: T;
  public constructor(t: T) _t := t; end constructor;
  public method Get(): T => _t;
end Box;

public class Program
  public static method Main()
    var b := new Box<Array<int>>([500, 7]);
    var a := b.Get();
    Console.WriteLine("lit-count=" + a.Count.ToString());
  end Main;
end Program;
