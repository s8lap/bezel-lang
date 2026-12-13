//! case: s14_1_9702
//! doc: spec
//! section: 14.1
//! title: a two-parameter interface's first member binds to the first type argument
//! rule: An **instantiation** of a generic declaration is the constructed type or constructed member
//!   obtained by substituting type arguments for its type parameters
//! cites: 14.1, 7.5, 14.2
//! expect: run
//! stdout: 7
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe U7_bound_with_two_params_one_unused).
module Conf;
// trace: `IPair<int, string>` names an instantiation of IPair: each type argument binds to its own type parameter, so `First` has the type int and `Second` the type string (14.1). The bound `where E: IPair<int, string>` gives E the surface of that instantiation's members (14.2), so the read `e?.First` has type `int`. `CS` lists IPair<int, string> in its inheritance clause and declares the matching members, so it conforms (14.2 rule 1) and `DF<CS>` is admitted. `e` holds the non-null `new CS()`, so the `?.` access is performed (7.5) and yields 7; the `?? -1` arm is not taken.
public interface IPair<A, B>
  property First: A;
  property Second: B;
end IPair;
public class CS: IPair<int, string>
  private _f: int := 7;
  private _s: string := "s";
  public constructor() end constructor;
  public property First: int
    get => _f;
    set => do _f := value; end;
  end;
  public property Second: string
    get => _s;
    set => do _s := value; end;
  end;
end CS;
public class P
  static method DF<E>(e: E?): int? where E: IPair<int, string>
    return e?.First;
  end DF;
  public static method Main(): int
    Console.WriteLine(DF<CS>(new CS()) ?? -1);
    return 0;
  end Main;
end P;
