//! case: s12_7_0077
//! doc: spec
//! section: 12.7
//! title: a string returned by an override at an Object slot is neither a
//!   CUser nor an RUser, read and stored
//! rule: `is T` tests whether a value is an instance of `T` and produces
//!   `bool`. ... `string` is **runtime-managed**: its memory is reclaimed
//!   automatically.
//! cites: 12.7, 12.1, 4.6, 8.6
//! expect: run
//! stdout: 3000
//! notes: Harvested from r47-c-10219 (c05), a fix row for #10261 (also a
//!   gtest row); here the corpus keeps its stdout verdict. The loop repeats
//!   the reads and stores so a use of the freed box shows.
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

public class K
  public static method Of(x: Object?): int
    if x is CUser then
      return 7;
    end if;
    if x is RUser then
      return 3;
    end if;
    return 5;
  end Of;
end K;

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
  public name: string;

  public constructor()
    base();
    name := "hello";
  end constructor;

  public override method Get(): Object
    return this.name;
  end Get;
end Derived;

public class Holder
  private _f: Object?;

  public constructor()
  end constructor;

  public method Set(b: Base)
    _f := b.Get();
  end Set;

  public method Kind(): int => K.Of(_f);
end Holder;

public class Program
  public static method Main()
    var b: Base := new Derived();
    var s := 0;
    var i := 0;
    while i < 200 do
      i := i + 1;
      var u := b.Get();
      s := s + K.Of(u);
      u := b.Get();
      s := s + K.Of(u);
      var h := new Holder();
      h.Set(b);
      h.Set(b);
      s := s + h.Kind();
    end while;
    Console.WriteLine(s);
  end Main;
end Program;
