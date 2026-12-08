//! case: s14_2_8803
//! doc: spec
//! section: 14.2
//! title: a bound IGet<string> call at a class that implements the derived
//!   IChild<string>
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 11.2
//! expect: run
//! stdout: xg
//! issue: 10079
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, b02).
module Conf;
// trace: CC lists IChild<string>, which extends IGet<string>, so CC conforms to IGet<string> (14.2 clause 1). CC.Get("x") = "xg".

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
    Console.WriteLine(Go<CC>(new CC()));
  end Main;
end Prog;
