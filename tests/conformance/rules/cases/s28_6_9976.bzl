//! case: s28_6_9976
//! doc: spec
//! section: 28.6
//! title: an async method of the declaring class disposes another instance's owned field
//! rule: code of class C may dispose an owned field of any C instance it can reach
//! cites: 28.6
//! expect: run
//! output: dtor I\nend\ndtor I\ndtor I\ndtor I
//! issue: 11061
//! notes: Trace: after the delay b.F is disposed; then b.FN, a.F, a.FN at the scope ends. Base refuses.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;

public class I
  public N: int := 7;
  destructor
    Console.WriteLine("dtor I");
  end destructor;
end I;
public class C
  public owned F: I := new I();
  public owned FN: I? := new I();
  public static async method X(o: C): Task
    await Task.Delay(1);
    o.F.Dispose();
  end X;
end C;
public class Program
  public static async method Main(): Task<int>
    using var a := new C();
    using var b := new C();
    await C.X(b);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
