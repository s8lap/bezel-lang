//! case: s28_6_9958
//! doc: spec
//! section: 28.6
//! title: a null-conditional Dispose of another class's owned field is rejected
//! rule: read by code of the owning object's declaring type
//! cites: 28.6
//! expect: reject
//! diagnostic: Dispose
//! issue: 8503
module Conf;

public class I: IDisposable
  destructor
    Console.WriteLine("disposed");
  end;
end I;
public class Box
  public owned F: I? := new I();
end Box;
public class Program
  public static method Main(): int
    var a: Box? := new Box();
    a?.F?.Dispose();
    a?.Dispose();
    return 0;
  end Main;
end Program;
