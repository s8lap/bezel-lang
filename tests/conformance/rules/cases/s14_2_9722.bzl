//! case: s14_2_9722
//! doc: spec
//! section: 14.2
//! title: a member the bound's interface does not declare is refused at a bound
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which
//!   conformance category T belongs to; the body cannot tell whether T was satisfied by a
//!   class, a record, an enum, an interface, a primitive, or another type parameter, and
//!   does not need to.
//! cites: 14.2, 3.6
//! expect: reject
//! diagnostic: no member `Missing`
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe R2_bound_read_undeclared_member).
module Conf;
// trace: The bound `where E: IGet<string>` gives E the surface of IGet<string>'s members (14.2): `Last` and nothing else. `Missing` is among neither, so the body's use of it names no member of E's surface (3.6 rule 2) and the read is refused at that line. The accepting twin is s14_2_9724, which reads the declared member instead.
public interface IGet<T>
  property Last: T;
end IGet;
public class P
  static method DN<E>(e: E?): string? where E: IGet<string>
    return e?.Missing;
  end DN;
  public static method Main(): int
    Console.WriteLine("x");
    return 0;
  end Main;
end P;
