//! case: s11_2_9848
//! doc: spec
//! section: 11.2
//! title: an abstract class declares an interface member abstract and a subclass overrides it
//! rule: A member that the class neither implements nor inherits in a matching form is declared
//!   `public abstract` (§12.5), and leaving it out is a compile error at the class
//! cites: 11.2, 12.5
//! expect: run
//! output: 2
//!   4
module Conf;

public interface ICount
  method Count(): int;
end ICount;

public abstract class Base: ICount
  public abstract method Count(): int;

  public method Twice(): int => Count() * 2;
end Base;

public class Two: Base
  public override method Count(): int => 2;
end Two;

public class Program
  public static method Main()
    using var t := new Two();
    var c: ICount := t;
    Console.WriteLine(c.Count());
    Console.WriteLine(t.Twice());
  end Main;
end Program;
