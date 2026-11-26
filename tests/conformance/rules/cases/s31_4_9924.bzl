//! case: s31_4_9924
//! doc: spec
//! section: 31.4
//! title: a concrete subclass of an abstract IFailure-marked class is taken by an IFailure arm
//! rule: Every other `Exception`-derived class may list it, whatever its base
//! cites: 31.4, 31.2.1
//! expect: run
//! stdout: marked
//! issue: 8416
module Conf;

public abstract class Marked(message: string): Exception(message), IFailure
end Marked;

public class Concrete(message: string): Marked(message)
end Concrete;

public class Program
  public static method Main()
    try
      throw new Concrete("c");
    catch
      IFailure => Console.WriteLine("marked")
    end;
  end Main;
end Program;
