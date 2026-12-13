//! case: s14_2_9725
//! doc: spec
//! section: 14.2
//! title: a type argument that conforms to the bound is admitted at the call
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2, 7.5, 11.2
//! expect: run
//! stdout: z
//! notes: Accepting twin of s14_2_9723 (harvested from the #10641/#10645 review, r46-rev-typeparam-member, probe R3_bound_read_wrong_constraint): the same bound and the same call, with a type argument that that conforms to it.
module Conf;
// trace: `where E: IGet<string>` admits exactly the substitutions for which E conforms to IGet<string> (14.2). `CS` lists IGet<string> in its inheritance clause and declares the matching member, so it conforms (14.2 rule 1) and `CS` is among the substitutions the bound admits; the call `DN<CS>` is therefore admitted at that site. `e` holds the non-null `new CS()`, so the `?.` access is performed (7.5) and yields `z`; the `?? "null"` arm is not taken.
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
