//! case: s7_9_7453
//! doc: spec
//! section: 7.9
//! title: a bare T field under where T: value, new() needs no initializer and reads its zero value
//! rule: every value type the property admits
//! cites: 7.10, 14.2, 17.11
//! expect: run
//! output: 0
//! issue: 10182
//! notes: harvested from the rev-m02-ff1 review (e01)
module Conf;
public class Box<T> where T: value, new()
  public v: T;
end Box;
public class Program
  public static method Main(): int
    var b := new Box<int>();
    Console.WriteLine(b.v);
    return 0;
  end Main;
end Program;
