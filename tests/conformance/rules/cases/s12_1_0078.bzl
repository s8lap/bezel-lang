//! case: s12_1_0078
//! doc: spec
//! section: 12.1
//! title: through a Derived-typed reference the override runs and its class
//!   result answers 7 twice
//! rule: To override a virtual member in a derived class, mark the matching
//!   member `override`.
//! cites: 12.1
//! expect: run
//! output: 7
//!   7
//! notes: Harvested from r47-c-10219 (c04): the control for #10219, the
//!   reader that never believed the result was a box; the local is rebound
//!   to a second call result.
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
    using var d := new Derived();
    var u := d.Get();
    Console.WriteLine(u.Id());
    u := d.Get();
    Console.WriteLine(u.Id());
  end Main;
end Program;
