//! case: s5_1_9701
//! doc: spec
//! section: 5.1
//! title: a bound read whose type matches the target converts implicitly
//! rule: A value of one type implicitly converts to another when no programmer-visible information
//!   is lost — or, for the floating-point cases noted below, when the operation is universally
//!   safe enough that explicit casts would create unjustified noise.
//! cites: 5.1, 14.2, 14.1
//! expect: run
//! stdout: 42
//! notes: Accepting twin of s5_1_9700 (harvested from the #10641/#10645 review, r46-rev-typeparam-member, probe R1_bound_read_into_wrong_type): the same bound read with a target type the read's type converts to implicitly.
module Conf;
// trace: The bound `where E: IGet<int>` gives E the surface of IGet<int>'s members (14.2), so the read `e?.Last` has the type of `Last` at the substitution int, an `int` (14.1). An `int` converts implicitly to the nullable form `int?` with nothing lost (5.1), so the return statement is admitted. `e` holds the non-null `new CS()`, so the `?.` access is performed (7.5) and yields 42; the `?? -1` arm is not taken.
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
