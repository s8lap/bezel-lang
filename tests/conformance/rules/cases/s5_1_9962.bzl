//! case: s5_1_9962
//! doc: spec
//! section: 5.1
//! title: a user-interface-bounded type parameter converts to the interface at an argument (enum)
//! rule: a type parameter to an interface or class its constraints guarantee
//! cites: 5.1, 14.2
//! expect: run
//! output: 4
//! notes: Harvested from the #10179 review (rev-m106): a type parameter bounded by a USER interface passed at an interface-typed parameter.
module Conf;

public interface IUser
  method Id(): int;
end IUser;

public enum EUser: IUser
  A, B;

  public method Id(): int => 4;
end EUser;

public class H
  public static method F<T>(m: T): int where T: IUser
    return H.Use(m);
  end F;

  public static method Use(u: IUser): int => u.Id();
end H;

public class Program
  public static method Main()
    Console.WriteLine(H.F(EUser.A));
  end Main;
end Program;
