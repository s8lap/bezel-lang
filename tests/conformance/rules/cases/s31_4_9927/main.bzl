//! case: s31_4_9927
//! doc: spec
//! section: 31.4
//! title: a class under an imported plain Exception subclass may list IFailure; its base stays unmarked
//! rule: Every other `Exception`-derived class may list it, whatever its base
//! cites: 31.4, 2.2
//! expect: run
//! output: child F
//!   lib base E
//! issue: 8416
module App;

import Lib;

public class Child(message: string): Base(message), IFailure
end Child;

public class Program
  public static method Main()
    try
      throw new Child("x");
    catch
      IFailure => Console.WriteLine("child F")
    end;
    try
      try
        Raiser.Raise(4);
      catch
        IFailure => Console.WriteLine("WRONG lib base F")
      end;
    catch
      Exception => Console.WriteLine("lib base E")
    end;
  end Main;
end Program;
