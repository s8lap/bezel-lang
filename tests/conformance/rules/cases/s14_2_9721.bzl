//! case: s14_2_9721
//! doc: spec
//! section: 14.2
//! title: a METHOD of the bound's interface is reachable through the bound
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which
//!   conformance category T belongs to; the body cannot tell whether T was satisfied by a
//!   class, a record, an enum, an interface, a primitive, or another type parameter, and
//!   does not need to.
//! cites: 14.2, 7.5, 14.1
//! expect: run
//! stdout: z!
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe M7_method_twin_at_bound).
module Conf;
// trace: The bound `where E: IGet<string>` gives E the surface of IGet<string>, methods included (14.2); substituting string for IGet's type parameter makes `Get`'s parameter and result `string` (14.1). `CS` declares the matching method, so it conforms (14.2 rule 1) and `DN<CS>` is admitted. `e` holds the non-null `new CS()`, so the `?.` call is performed (7.5) and yields `z` + `!`, `z!`; the `?? "null"` arm is not taken.
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class CS: IGet<string>
  public constructor() end constructor;
  public method Get(x: string): string
    return x + "!";
  end Get;
end CS;
public class P
  static method DN<E>(e: E?): string? where E: IGet<string>
    return e?.Get("z");
  end DN;
  public static method Main(): int
    Console.WriteLine(DN<CS>(new CS()) ?? "null");
    return 0;
  end Main;
end P;
