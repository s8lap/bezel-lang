//! case: s5_1_9965
//! doc: spec
//! section: 5.1
//! title: a user-interface-bounded type parameter converts to the interface in a generic class's members
//! rule: a type parameter to an interface or class its constraints guarantee
//! cites: 5.1, 14.2
//! expect: run
//! output: 4
//!   4
//! notes: Harvested from the #10179 review (rev-m106): a type parameter bounded by a USER interface passed at an interface-typed parameter.
//!   The field `v: T` is read where T is the class's bounded parameter.
module Conf;

public interface IUser
  method Id(): int;
end IUser;

public enum EUser: IUser
  A, B;

  public method Id(): int => 4;
end EUser;

public class H
  public static method Use(u: IUser): int => u.Id();
end H;

public class Box<T> where T: IUser
  public v: T;

  public constructor(x: T)
    this.v := x;
  end constructor;

  public method Id(): int => H.Use(this.v);

  public method Store(): int
    var i: IUser := this.v;
    return i.Id();
  end Store;
end Box;

public class Program
  public static method Main()
    using var b := new Box<EUser>(EUser.A);
    Console.WriteLine(b.Id());
    Console.WriteLine(b.Store());
  end Main;
end Program;
