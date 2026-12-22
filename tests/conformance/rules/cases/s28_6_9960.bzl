//! case: s28_6_9960
//! doc: spec
//! section: 28.6
//! title: the declaring class may dispose another instance's owned field through `?.`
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
public class Box
  public owned F: I? := new I();
  public method Close(other: Box?)
    other?.F?.Dispose();
    if other is not null then
      other.F := null;
    end if;
  end Close;
end Box;
public class Program
  public static method Main(): int
    using var a := new Box();
    using var b := new Box();
    a.Close(b);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
