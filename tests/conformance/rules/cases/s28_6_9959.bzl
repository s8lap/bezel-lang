//! case: s28_6_9959
//! doc: spec
//! section: 28.6
//! title: a null-conditional chain may dispose the owned field of an owned child in the declaring class
//! rule: code of class C may dispose an `owned` field of any C instance it can reach
//! cites: 28.6, 13.1
//! expect: run
//! output: disposed\nend\ndisposed
module Conf;

public class I: IDisposable
  destructor
    Console.WriteLine("disposed");
  end;
end I;
public class Node
  public owned Left: Node? := null;
  public owned Item: I? := new I();
  public method CloseLeft()
    this.Left?.Item?.Dispose();
  end CloseLeft;
end Node;
public class Program
  public static method Main(): int
    using var a := new Node();
    a.Left := new Node();
    a.CloseLeft();
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
