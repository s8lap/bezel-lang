//! case: s5_1_9964
//! doc: spec
//! section: 5.1
//! title: a user-interface-bounded type parameter converts to the interface in a lambda parameter and capture
//! rule: a type parameter to an interface or class its constraints guarantee
//! cites: 5.1, 14.2
//! expect: run
//! output: 4
//!   4
//!   9
//!   9
//! notes: Harvested from the #10179 review (rev-m106): a type parameter bounded by a USER interface passed at an interface-typed parameter.
module Conf;

public interface IUser
  method Id(): int;
end IUser;

public enum EUser: IUser
  A, B;

  public method Id(): int => 4;
end EUser;

public record RUser: IUser
  public method Id(): int => 9;
end RUser;

public class H
  public static method F<T>(m: T): int where T: IUser
    var g := lambda(x: T): int => H.Use(x);
    return g(m);
  end F;

  public static method G<T>(m: T): int where T: IUser
    var g := lambda(): int => H.Use(m);
    return g();
  end G;

  public static method Use(u: IUser): int => u.Id();
end H;

public class Program
  public static method Main()
    Console.WriteLine(H.F(EUser.A));
    Console.WriteLine(H.G(EUser.B));
    Console.WriteLine(H.F(new RUser()));
    Console.WriteLine(H.G(new RUser()));
  end Main;
end Program;
