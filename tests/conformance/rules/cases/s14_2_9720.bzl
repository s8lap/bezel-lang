//! case: s14_2_9720
//! doc: spec
//! section: 14.2
//! title: a member the bound's type parameter does not mention keeps its own declared type
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which
//!   conformance category T belongs to; the body cannot tell whether T was satisfied by a
//!   class, a record, an enum, an interface, a primitive, or another type parameter, and
//!   does not need to.
//! cites: 14.2, 7.5, 14.1
//! expect: run
//! stdout: 3
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe M5_bound_member_not_type_param).
module Conf;
// trace: The bound `where E: IGet<string>` gives E the surface of IGet<string>'s members (14.2). `Len` is declared `int` and does not mention IGet's type parameter, so substituting string for it changes nothing: `Len` stays an `int` property (14.1). `CS` conforms to IGet<string> (14.2 rule 1), so `DL<CS>` is admitted; `e` holds the non-null `new CS()`, so the `?.` access is performed (7.5) and yields 3; the `?? -1` arm is not taken.
public interface IGet<T>
  property Last: T;
  property Len: int;
end IGet;
public class CS: IGet<string>
  private _v: string := "z";
  private _n: int := 3;
  public constructor() end constructor;
  public property Last: string
    get => _v;
    set => do _v := value; end;
  end;
  public property Len: int
    get => _n;
    set => do _n := value; end;
  end;
end CS;
public class P
  static method DL<E>(e: E?): int? where E: IGet<string>
    return e?.Len;
  end DL;
  public static method Main(): int
    Console.WriteLine(DL<CS>(new CS()) ?? -1);
    return 0;
  end Main;
end P;
