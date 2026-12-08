//! case: s14_2_8802
//! doc: spec
//! section: 14.2
//! title: a bound call through a derived generic interface reaches the
//!   inherited member (#10430 repro)
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 11.2
//! expect: run
//! stdout: xgo
//! issue: 10430
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, b01).
module Conf;
// trace: IChild<string> extends IGet<string>, so Get is in the bound surface. CC.Get("x") = "xg"; CC.Other() = "o"; concatenation "xgo".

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
  public static method Go<E>(e: E): string where E: IChild<string>
    return e.Get("x") + e.Other();
  end Go;
  public static method Main()
    Console.WriteLine(Go<CC>(new CC()));
  end Main;
end Prog;
