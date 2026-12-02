//! case: s15_4_6710
//! doc: spec
//! section: 15.4
//! title: a collection literal at Set's T parameter through a derived-class receiver targets Array<int>
//! rule: A collection literal has no standalone type. It is well-typed only in a context that provides the target type: a **type annotation**, or the parameter type of a method call.
//! cites: 15.4, 14.1
//! expect: run
//! stdout: count=3
//! issue: 10153
module Conf;

public class Box<T>
  protected _t: T;
  public constructor(t: T) _t := t; end constructor;
  public method Get(): T => _t;
  public method Set(v: T) _t := v; end Set;
end Box;

public class D: Box<Array<int>>
  public constructor() base(new Array<int>(1, 1)); end constructor;
end D;

public class C
  public static method Main()
    var d := new D();
    d.Set([3, 4, 5]);
    Console.WriteLine("count=" + d.Get().Count.ToString());
  end Main;
end C;
