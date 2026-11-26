//! case: l6_1_9920
//! doc: stdlib
//! section: 6.1
//! title: in an awaited task an IFailure arm takes TimeoutException and a marked user class, not unmarked ones
//! rule: public class TimeoutException: Exception, IFailure
//! cites: 6.1, 31.4, 30.9
//! expect: run
//! output: 0 value 0
//!   1 F
//!   2 F
//!   3 E
//!   4 E
//! issue: 8414
module Conf;

import System.Threading;

public class Net(message: string): Exception(message), IFailure
end Net;

public class Program
  public static async method Load(kind: int): Task<int>
    await Task.Delay(1);
    if kind = 1 then throw new Net("n"); end;
    if kind = 2 then throw new TimeoutException("t"); end;
    if kind = 3 then throw new InvalidOperationException("ioe"); end;
    if kind = 4 then throw new OperationCanceledException("c"); end;
    return kind;
  end Load;

  public static async method Main(): Task
    for var k in 0..4 do
      using var t := Program.Load(k);
      try
        const n := await t;
        Console.WriteLine($"{k} value {n}");
      catch
        IFailure => Console.WriteLine($"{k} F"),
        Exception => Console.WriteLine($"{k} E")
      end;
    end for;
  end Main;
end Program;
