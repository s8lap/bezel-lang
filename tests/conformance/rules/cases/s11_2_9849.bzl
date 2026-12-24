//! case: s11_2_9849
//! doc: spec
//! section: 11.2
//! title: an abstract class inherits the member that implements a listed interface
//! rule: A member that the class neither implements nor inherits in a matching form is declared
//!   `public abstract` (§12.5), and leaving it out is a compile error at the class
//! cites: 11.2, 12.5
//! expect: run
//! output: 7
//!   leaf
module Conf;

public interface ICount
  method Count(): int;
end ICount;

public class Root
  public method Count(): int => 7;
end Root;

public abstract class Mid: Root, ICount
  public abstract method Name(): string;
end Mid;

public class Leaf: Mid
  public override method Name(): string => "leaf";
end Leaf;

public class Program
  public static method Main()
    using var l := new Leaf();
    var c: ICount := l;
    Console.WriteLine(c.Count());
    Console.WriteLine(l.Name());
  end Main;
end Program;
