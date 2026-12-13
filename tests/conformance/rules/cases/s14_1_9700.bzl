//! case: s14_1_9700
//! doc: spec
//! section: 14.1
//! title: an interface-typed receiver's property read yields the instantiated member's type
//! rule: An **instantiation** of a generic declaration is the constructed type or constructed member
//!   obtained by substituting type arguments for its type parameters
//! cites: 14.1, 7.5, 11.2
//! expect: run
//! stdout: z
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe M1_direct_iface_receiver).
module Conf;
// trace: `IGet<string>` names an instantiation of IGet: substituting string for its type parameter makes `Last` a `string` property (14.1). The receiver `c` is that instantiation, so the read `c?.Last` has type `string`. `c` holds a non-null `new CS()`, so the `?.` access is performed (7.5) and yields `z`; the `?? "null"` arm is not taken.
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
  public static method Main(): int
    var c: IGet<string> := new CS();
    Console.WriteLine(c?.Last ?? "null");
    return 0;
  end Main;
end P;
