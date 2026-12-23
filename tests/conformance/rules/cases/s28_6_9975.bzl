//! case: s28_6_9975
//! doc: spec
//! section: 28.6
//! title: a derived class may not dispose the inherited owned field of another instance
//! rule: an inherited field is a borrow receiver there, its declaring class's to
//!   dispose
//! cites: 28.6, 28.8.1
//! expect: reject
//! diagnostic: through a field read
//! notes: Trace: D is not the declaring type of C.F, so o.F is a borrow receiver in D.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;

public class I
  public N: int := 7;
  destructor
    Console.WriteLine("dtor I");
  end destructor;
end I;
public class C
  public owned F: I := new I();
end C;
public class D: C
  public method X(o: C)
    o.F.Dispose();
  end X;
end D;
public class Program
  public static method Main(): int
    using var d := new D();
    using var c := new C();
    d.X(c);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
