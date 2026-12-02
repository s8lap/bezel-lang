//! case: s15_4_6711
//! doc: spec
//! section: 15.4
//! title: a collection literal at Set on a Box<Array<U>> receiver in a generic context targets Array<U>
//! rule: A collection literal has no standalone type. It is well-typed only in a context that provides the target type: a **type annotation**, or the parameter type of a method call.
//! cites: 15.4, 14.1
//! expect: run
//! stdout: count=2
//! issue: 10153
module Conf;

public class Box<T>
  protected _t: T;
  public constructor(t: T) _t := t; end constructor;
  public method Get(): T => _t;
  public method Set(v: T) _t := v; end Set;
end Box;

public class W<U>
  public static method Fill(b: Box<Array<U>>, x: U)
    b.Set([x, x]);
  end Fill;
end W;

public class C
  public static method Main()
    var b := new Box<Array<int>>(new Array<int>(1, 1));
    W<int>.Fill(b, 4);
    Console.WriteLine("count=" + b.Get().Count.ToString());
  end Main;
end C;
