//! case: s14_2_9724
//! doc: spec
//! section: 14.2
//! title: a declared member read at a bound yields the substituted type's value
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which
//!   conformance category T belongs to; the body cannot tell whether T was satisfied by a
//!   class, a record, an enum, an interface, a primitive, or another type parameter, and
//!   does not need to.
//! cites: 14.2, 7.5, 14.1
//! expect: run
//! stdout: z
//! notes: Accepting twin of s14_2_9722 (harvested from the #10641/#10645 review, r46-rev-typeparam-member, probe R2_bound_read_undeclared_member): the same bound and the same read, with the declared member `Last` in place of the undeclared `Missing`.
module Conf;
// trace: The bound `where E: IGet<string>` gives E the surface of IGet<string>'s members (14.2); substituting string for IGet's type parameter makes `Last` a `string` property (14.1). `CS` lists IGet<string> in its inheritance clause and declares the matching member, so it conforms (14.2 rule 1) and `DN<CS>` is admitted. `e` holds the non-null `new CS()`, so the `?.` access is performed (7.5) and yields `z`; the `?? "null"` arm is not taken.
public interface IGet<T>
  property Last: T;
end IGet;
public class CS: IGet<string>
  private _v: string := "z";
  public constructor() end constructor;
  public property Last: string
    get => _v;
    set => do _v := value; end;
  end;
end CS;
public class P
  static method DN<E>(e: E?): string? where E: IGet<string>
    return e?.Last;
  end DN;
  public static method Main(): int
    Console.WriteLine(DN<CS>(new CS()) ?? "null");
    return 0;
  end Main;
end P;
