//! case: s12_1_0076
//! doc: spec
//! section: 12.1
//! title: a call through a Base reference runs the object's own body; the
//!   record result at IUser answers Id
//! rule: To override a virtual member in a derived class, mark the matching
//!   member `override`.
//! cites: 12.1, 8.6
//! expect: run
//! output: 3
//!   7
//! notes: Harvested from r47-c-10219 (c01). The corpus checks stdout only;
//!   the producer measured a pre-existing leak of the boxed result on this
//!   shape, which no corpus case can observe.
module Conf;

public interface IUser
  method Id(): int;
end IUser;

public record RUser: IUser
  public method Id(): int => 3;
end RUser;

public class CUser: IUser
  public method Id(): int => 7;
end CUser;

public class Base
  public v: RUser;

  public constructor()
    v := new RUser();
  end constructor;

  public virtual method Get(): IUser
    return this.v;
  end Get;
end Base;

public class Derived: Base
  public owned c: CUser;

  public constructor()
    base();
    c := new CUser();
  end constructor;

  public override method Get(): IUser
    return this.c;
  end Get;
end Derived;

public class Program
  public static method Main()
    var b: Base := new Base();
    using var d: Base := new Derived();
    Console.WriteLine(b.Get().Id());
    Console.WriteLine(d.Get().Id());
  end Main;
end Program;
