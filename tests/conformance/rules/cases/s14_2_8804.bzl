//! case: s14_2_8804
//! doc: spec
//! section: 14.2
//! title: an interface type as the substitution of a bound E: IGet<string>
//!   dispatches through the interface
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 11.2
//! expect: run
//! stdout: xg
//! issue: 10079
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, b05).
module Conf;
// trace: IChild<string> extends IGet<string>, so the interface itself conforms (14.2 clause 3). The call dispatches to the runtime class CC.Get("x") = "xg".

public interface IGet<T>
  method Get(x: T): T;
end IGet;
public interface IChild<T>: IGet<T>
  method Other(): T;
end IChild;
public class CC: IChild<string>
  public method Get(x: string): string
    return x + "g";
  end Get;
  public method Other(): string
    return "o";
  end Other;
end CC;
public class Prog
  public static method Go<E>(e: E): string where E: IGet<string>
    return e.Get("x");
  end Go;
  public static method Main()
    var c: IChild<string> := new CC();
    Console.WriteLine(Go<IChild<string>>(c));
  end Main;
end Prog;
