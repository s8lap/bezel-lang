//! case: s14_2_9718
//! doc: spec
//! section: 14.2
//! title: a bound naming a NON-generic interface exposes that interface's members
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which
//!   conformance category T belongs to; the body cannot tell whether T was satisfied by a
//!   class, a record, an enum, an interface, a primitive, or another type parameter, and
//!   does not need to.
//! cites: 14.2, 7.5, 11.2
//! expect: run
//! stdout: q
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe M3_bound_non_generic_iface).
module Conf;
// trace: The bound `where E: IPlain` gives E the surface of IPlain's members (14.2). IPlain declares no type parameter, so nothing is substituted and `Last` keeps its declared type `string`; `CS` lists IPlain in its inheritance clause and declares the matching member, so `CS` conforms (14.2 rule 1) and the call `DN<CS>` is admitted. `e` holds the non-null `new CS()`, so the `?.` access is performed (7.5) and yields the class's `Last`, `q`; the `?? "null"` arm is not taken.
public interface IPlain
  property Last: string;
end IPlain;
public class CS: IPlain
  private _v: string := "q";
  public constructor() end constructor;
  public property Last: string
    get => _v;
    set => do _v := value; end;
  end;
end CS;
public class P
  static method DN<E>(e: E?): string? where E: IPlain
    return e?.Last;
  end DN;
  public static method Main(): int
    Console.WriteLine(DN<CS>(new CS()) ?? "null");
    return 0;
  end Main;
end P;
