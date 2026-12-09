//! case: s7_9_7454
//! doc: spec
//! section: 7.9
//! title: an inline [3]T field under where T: value, new() needs no initializer
//! rule: An inline-array field is defaultable exactly when its element type is
//! cites: 7.10, 14.2, 17.11
//! expect: run
//! output: 0
//! issue: 10231
//! notes: harvested from the rev-m02-ff1 review (e02)
module Conf;
public class Box<T> where T: value, new()
  public v: [3]T;
end Box;
public class Program
  public static method Main(): int
    var b := new Box<int>();
    Console.WriteLine(b.v[1]);
    return 0;
  end Main;
end Program;
