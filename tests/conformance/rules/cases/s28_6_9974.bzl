//! case: s28_6_9974
//! doc: spec
//! section: 28.6
//! title: a sibling nested class may not dispose another nested class's owned field
//! rule: code of class C may dispose an owned field of any C instance it can reach
//! cites: 28.6, 11.6
//! expect: reject
//! diagnostic: through a field read
//! notes: Trace: B1 is neither A1 nor nested in it (11.6 gives siblings no grant), so the admission by declaring type does not reach o.F.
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
public class O
  public class A1
    public owned F: I := new I();
  end A1;
  public class B1
    public method X(o: A1)
      o.F.Dispose();
    end X;
  end B1;
end O;
public class Program
  public static method Main(): int
    using var a := new O.A1();
    using var b := new O.B1();
    b.X(a);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
