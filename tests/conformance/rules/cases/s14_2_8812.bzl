//! case: s14_2_8812
//! doc: spec
//! section: 14.2
//! title: a bound call at a record receiver
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 9.1
//! expect: run
//! stdout: r#
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, e01).
module Conf;
// trace: RP lists IGet<string> and declares Get (14.2 clause 2). RP("#").Get("r") = "r"+"#" = "r#".

public interface IGet<T>
  method Get(x: T): T;
end IGet;
public record RP(Tag: string): IGet<string>
  public method Get(x: string): string
    return x + Tag;
  end Get;
end RP;
public class Prog
  public static method F<E>(e: E): string where E: IGet<string>
    return e.Get("r");
  end F;
  public static method Main()
    Console.WriteLine(F<RP>(new RP("#")));
  end Main;
end Prog;
