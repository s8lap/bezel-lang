//! case: s28_6_9978
//! doc: spec
//! section: 28.6
//! title: the object expression of an owned-field Dispose() runs once
//! rule: code of class C may dispose an owned field of any C instance it can reach
//! cites: 28.6
//! expect: run
//! output: me\ndtor I\nend\ndtor I\ndtor I
//! issue: 11061
//! notes: Trace: o.Me() runs once and prints me; its F is disposed; FN and the OF element go at the scope end. Base refuses.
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
  public owned FN: I? := new I();
  public owned OF: OwningArray<I> := new OwningArray<I>();
  public static method Make(): owned C
    Console.WriteLine("make");
    return new C();
  end Make;
  public method Me(): C
    Console.WriteLine("me");
    return this;
  end Me;
  public static method X(o: C)
    o.Me().F.Dispose();
  end X;
end C;
public class Program
  public static method Main(): int
    using var a := new C();
    a.OF.Add(new I());
    C.X(a);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
