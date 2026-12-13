//! case: s14_2_9719
//! doc: spec
//! section: 14.2
//! title: a VALUE-typed member read at a bound keeps the substituted value type
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which
//!   conformance category T belongs to; the body cannot tell whether T was satisfied by a
//!   class, a record, an enum, an interface, a primitive, or another type parameter, and
//!   does not need to.
//! cites: 14.2, 7.5, 14.1
//! expect: run
//! stdout: 42
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe M4_bound_value_typed_member).
module Conf;
// trace: The bound `where E: IGet<int>` gives E the surface of IGet<int>'s members (14.2); substituting int for IGet's type parameter makes `Last` an `int` property (14.1), not a reference. `CS` lists IGet<int> in its inheritance clause and declares `Last: int`, so it conforms (14.2 rule 1) and `DN<CS>` is admitted. `e` holds the non-null `new CS()`, so the `?.` access is performed (7.5) and yields the class's `Last`, 42; the `?? -1` arm is not taken.
public interface IGet<T>
  property Last: T;
end IGet;
public class CS: IGet<int>
  private _v: int := 42;
  public constructor() end constructor;
  public property Last: int
    get => _v;
    set => do _v := value; end;
  end;
end CS;
public class P
  static method DN<E>(e: E?): int? where E: IGet<int>
    return e?.Last;
  end DN;
  public static method Main(): int
    Console.WriteLine(DN<CS>(new CS()) ?? -1);
    return 0;
  end Main;
end P;
