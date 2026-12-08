//! case: s14_2_8814
//! doc: spec
//! section: 14.2
//! title: a bound call at an enum receiver
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 10.5
//! expect: run
//! stdout: ce
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, e09).
module Conf;
// trace: Col lists IGet<string> and declares Get (14.2 clause 4). Col.Red.Get("c") = "c"+"e" = "ce".

public interface IGet<T>
  method Get(x: T): T;
end IGet;
public enum Col: IGet<string>
  Red, Green;
  public method Get(x: string): string
    return x + "e";
  end Get;
end Col;
public class Prog
  public static method F<E>(e: E): string where E: IGet<string>
    return e.Get("c");
  end F;
  public static method Main()
    Console.WriteLine(F<Col>(Col.Red));
  end Main;
end Prog;
