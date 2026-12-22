//! case: s9_2_0036
//! doc: spec
//! section: 9.2
//! title: new R() is rejected when one stored member has no initializer
//! rule: Where one of them has no initializer, `new R()` is a compile error naming that member
//! cites: 9.2, 22.8
//! expect: reject
//! diagnostic: Port
//! issue: 10300
module Conf;

public record Partial
  public Port: int;
  public Backlog: int := 16;
end Partial;

public class Program
  public static method Main()
    var c := new Partial();
    Console.WriteLine(c.Port);
  end Main;
end Program;
