//! case: s14_2_9723
//! doc: spec
//! section: 14.2
//! title: a type argument that does not satisfy the bound is refused
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2, 11.2
//! expect: reject
//! diagnostic: does not satisfy the constraint `where E: IGet<string>`
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe R3_bound_read_wrong_constraint).
module Conf;
// trace: `where E: IGet<string>` admits exactly the substitutions for which E conforms to IGet<string> (14.2). `CS` lists IGet<int> in its inheritance clause, so it conforms to IGet<int> and not to IGet<string>: conformance is decided per instantiation, after substituting the type arguments (3.6 rule 2). `CS` is therefore not among the substitutions the bound admits, and the call `DN<CS>` is refused at that site. The accepting twin is s14_2_9725, which instantiates the same method with a conforming type.
public interface IGet<T>
  property Last: T;
end IGet;
public class CS: IGet<int>
  private _v: int := 5;
  public constructor() end constructor;
  public property Last: int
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
