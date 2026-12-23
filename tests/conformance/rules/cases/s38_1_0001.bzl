//! case: s38_1_0001
//! doc: spec
//! section: 38.1
//! title: a second field initializer cannot consume the same owned primary-constructor parameter
//! rule: the binding is unreadable until reassigned, and discharge machinery skips it
//! cites: 22.10
//! expect: reject
//! diagnostic: moved
//! issue: 11275
//! notes: issue 11275
module Conf;
import System;
public class I
  public N: int := 7;
  destructor Console.WriteLine("dtor I"); end destructor;
end I;
public class W(owned v: I)
  private owned _i: I := v;
end W;
public class T2(owned v: I)
  private owned _a: W := new W(v);
  private owned _b: W := new W(v);
end T2;
public class Program
  public static method Main(): int
    using var t := new T2(new I());
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
