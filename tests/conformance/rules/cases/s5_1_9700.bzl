//! case: s5_1_9700
//! doc: spec
//! section: 5.1
//! title: a bound read of a string type is not implicitly convertible to an int target
//! rule: A value of one type implicitly converts to another when no programmer-visible information
//!   is lost — or, for the floating-point cases noted below, when the operation is universally
//!   safe enough that explicit casts would create unjustified noise.
//! cites: 5.1, 14.2
//! expect: reject
//! diagnostic: not implicitly convertible to the target type
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe R1_bound_read_into_wrong_type).
module Conf;
// trace: The bound `where E: IGet<string>` gives E the surface of IGet<string>'s members (14.2), so the read `e?.Last` has the type of `Last` at the substitution string, a `string`. A value of one type implicitly converts to another only when no programmer-visible information is lost (5.1): no conversion in that section carries a `string` to an `int`, so the returned value does not convert to the `int?` target and the return statement is refused at that line. The accepting twin is s5_1_9701, whose target type matches the read.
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
  static method DN<E>(e: E?): int? where E: IGet<string>
    return e?.Last;
  end DN;
  public static method Main(): int
    Console.WriteLine(DN<CS>(new CS()) ?? -1);
    return 0;
  end Main;
end P;
