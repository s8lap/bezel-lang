//! case: s28_6_9979
//! doc: spec
//! section: 28.6
//! title: the declaring class disposes its owned field on a derived instance
//! rule: code of class C may dispose an owned field of any C instance it can reach
//! cites: 28.6
//! expect: run
//! output: dtor I\nend\ndtor I
//! issue: 11061
//! notes: Trace: C.X disposes d.F; c.F goes at c's scope end, d.F is then a no-op. Base refuses.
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
  public method X(o: D)
    o.F.Dispose();
  end X;
end C;
public class D: C
end D;
public class Program
  public static method Main(): int
    using var d := new D();
    using var c := new C();
    c.X(d);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
