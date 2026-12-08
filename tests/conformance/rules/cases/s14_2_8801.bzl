//! case: s14_2_8801
//! doc: spec
//! section: 14.2
//! title: a generic-interface bound call reaches an implementation inherited
//!   from a base class
//! rule: Implementation may be direct (the class declares the matching
//!   members), inherited (a base class declares them)
//! cites: 14.2, 11.2
//! expect: run
//! stdout: xb
//! issue: 10079
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, a10).
module Conf;
// trace: DerI inherits BaseI.Get (inherited implementation, 14.2 clause 1). DS<DerI> calls e.Get("x") through the bound IGet<string>: BaseI.Get("x") = "x"+"b" = "xb".

public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class BaseI: IGet<string>
  public method Get(x: string): string
    return x + "b";
  end Get;
end BaseI;
public class DerI: BaseI
end DerI;
public class Prog
  public static method DS<E>(e: E): string where E: IGet<string>
    return e.Get("x");
  end DS;
  public static method Main()
    Console.WriteLine(DS<DerI>(new DerI()));
  end Main;
end Prog;
