//! case: s12_7_0076
//! doc: spec
//! section: 12.7
//! title: is over an Object-typed override result tests the value's own
//!   type, not the base body's
//! rule: `is T` tests whether a value is an instance of `T` and produces
//!   `bool`.
//! cites: 12.7, 12.1, 8.6
//! expect: run
//! output: True
//!   False
//!   False
//!   True
//! notes: Harvested from r47-c-10219 (c03). The producing lane measured it
//!   red on the pre-fix base (the third line aborted with a refcount
//!   over-release of the box); #10219 is only narrowed, and the
//!   Task-through-Object override shape is not pinned here.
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

  public virtual method Get(): Object
    return this.v;
  end Get;
end Base;

public class Derived: Base
  public owned c: CUser;

  public constructor()
    base();
    c := new CUser();
  end constructor;

  public override method Get(): Object
    return this.c;
  end Get;
end Derived;

public class Program
  public static method Main()
    var b: Base := new Base();
    using var d: Base := new Derived();
    Console.WriteLine(b.Get() is RUser);
    Console.WriteLine(b.Get() is CUser);
    Console.WriteLine(d.Get() is RUser);
    Console.WriteLine(d.Get() is CUser);
  end Main;
end Program;
