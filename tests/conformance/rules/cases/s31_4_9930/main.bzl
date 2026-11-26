//! case: s31_4_9930
//! doc: spec
//! section: 31.4
//! title: an Exception subclass implementing an imported IFailure-extending interface is IFailure-marked
//! rule: Every other `Exception`-derived class may list it, whatever its base
//! cites: 31.4, 2.2
//! expect: run
//! output: lib F
//!   mine F
//! issue: 8416
module App;

import Lib;

public class Mine(message: string): Exception(message), ITrans
end Mine;

public class Program
  public static method Main()
    try
      Raiser.Raise(1);
    catch
      IFailure => Console.WriteLine("lib F")
    end;
    try
      throw new Mine("m");
    catch
      IFailure => Console.WriteLine("mine F")
    end;
  end Main;
end Program;
