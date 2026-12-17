//! case: s12_1_0077
//! doc: spec
//! section: 12.1
//! title: a local bound to the Base body's record result at IUser reads the
//!   record's member
//! rule: To override a virtual member in a derived class, mark the matching
//!   member `override`.
//! cites: 12.1, 8.6
//! expect: run
//! stdout: 3
//! notes: Harvested from r47-c-10219 (c02), the base-green twin of the
//!   #10219 repro: same slot, same reader, the dynamic type that was always
//!   right.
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
    var u := b.Get();
    Console.WriteLine(u.Id());
  end Main;
end Program;
