//! case: l7_5_9960
//! doc: stdlib
//! section: 7.5
//! title: an IFailure arm takes IOException, a subclass of it and TimeoutException, not other exceptions
//! rule: All derive from `IOException`, which derives from `Exception` and implements `IFailure`
//! cites: 7.5, 31.4, 14.2
//! expect: run
//! output: F
//!   F
//!   F
//!   E
//! issue: 8414
module Conf;

import System.IO;
import System.Threading;

public class DiskGone(message: string): IOException(message)
end DiskGone;

public class Program
  public static method Raise(k: int)
    if k = 1 then throw new IOException("io"); end if;
    if k = 2 then throw new TimeoutException("t"); end if;
    if k = 3 then throw new DiskGone("d"); end if;
    throw new InvalidOperationException("o");
  end Raise;

  public static method Main()
    for var k in 1..4 do
      try
        Program.Raise(k);
      catch
        IFailure => Console.WriteLine("F"),
        Exception => Console.WriteLine("E")
      end;
    end for;
  end Main;
end Program;
