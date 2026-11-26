//! case: s31_4_9923
//! doc: spec
//! section: 31.4
//! title: a class three levels below a user Exception base may list IFailure
//! rule: Every other `Exception`-derived class may list it, whatever its base
//! cites: 31.4
//! expect: run
//! stdout: ok
//! issue: 8416
module Conf;

public class D1(message: string): Exception(message)
end D1;

public class D2(message: string): D1(message)
end D2;

public class D3(message: string): D2(message), IFailure
end D3;

public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
