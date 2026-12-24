//! case: s37_3_5002
//! doc: spec
//! section: 37.3
//! title: an expression body disposes an owned field of its own class
//! rule: … an `owned` field — or a slot of an owning inline array (§15.1.1) a
//!   field holds — read by code of the owning object's declaring type, … The
//!   field admission covers the §38.3 dispose-then-assign legacy and the
//!   destructor body's early close of a field (§38.4) unchanged, and it is by
//!   declaring type, matching §13.1's class-level privacy: code of class C may
//!   dispose an `owned` field of any C instance it can reach — the same access
//!   symmetry as any private-member touch.
//! cites: 37.3, 13.1, 36.7
//! expect: run
//! output: drop
//!   drop
//!   end
//! notes: the disposal is by declaring type, so a static method of the declaring
//!     class may dispose the field of any instance of it; r49-11139
//!     corpus-candidates/cand_exprbody_own_field.bzl (its own section is
//!     §28.6 in the review's note, which v0.374 moved to §37.3).
module Conf;

public class I
  destructor
    Console.WriteLine("drop");
  end destructor;
end I;

public class C
  public owned F: I := new I();
  public owned L: OwningArray<I> := [new I()];
  public static method X(o: C): () => o.F.Dispose();
  public static method Y(o: C): () => o.L.Dispose();
end C;

public class Program
  public static method Main(): int
    using var c := new C();
    C.X(c);
    C.Y(c);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
