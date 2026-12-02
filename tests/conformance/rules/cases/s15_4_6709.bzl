//! case: s15_4_6709
//! doc: spec
//! section: 15.4
//! title: a collection literal at a constructor parameter of type T targets the argument Array<int>
//! rule: A collection literal has no standalone type. It is well-typed only in a context that provides the target type: a **type annotation**, or the parameter type of a method call.
//! cites: 15.4, 14.1
//! expect: run
//! stdout: n=3
//! issue: 10135
module Conf;

public class Box<T>
  protected _t: T;
  public constructor(t: T) _t := t; end constructor;
  public method Get(): T => _t;
end Box;

public class Program
  public static method Main()
    var b := new Box<Array<int>>([1, 2, 3]);
    Console.WriteLine("n=" + b.Get().Count.ToString());
  end Main;
end Program;
