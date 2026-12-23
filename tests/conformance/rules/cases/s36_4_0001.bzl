//! case: s36_4_0001
//! doc: spec
//! section: 36.4
//! title: a record component of type Object is a borrow and cannot fill an owned Object parameter
//! rule: | Field access `obj.f` where `f` is not `owned` | Borrowed (source: `obj`) |
//! cites: 38.2
//! expect: reject
//! diagnostic: owned
//! issue: 11272
//! notes: issue 11272
module Conf;
import System;
public class I
  public N: int := 7;
  destructor Console.WriteLine("dtor I"); end destructor;
end I;
public record R(Value: Object);
public class Program
  static method EO(owned o: Object) Console.WriteLine("eo"); end EO;
  public static method Main(): int
    using var i := new I();
    var r := new R(i);
    EO(r.Value);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
