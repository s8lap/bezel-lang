//! case: s7_9_7455
//! doc: spec
//! section: 7.9
//! title: a T? field under an unconstrained T needs no initializer and holds null
//! rule: every nullable type, whose default is `null`
//! cites: 7.10
//! expect: run
//! output: null
//! issue: 10182
//! notes: harvested from the rev-m02-ff1 review (e06); the nullable counterpart of the bare T field cases
module Conf;
public class Box<T>
  public v: T?;
end Box;
public class Program
  public static method Main(): int
    var b := new Box<string>();
    if b.v = null then
      Console.WriteLine("null");
    else
      Console.WriteLine("set");
    end if;
    return 0;
  end Main;
end Program;
