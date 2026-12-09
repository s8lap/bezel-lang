//! case: l4_19_8802
//! doc: stdlib
//! section: 4.19
//! title: a write through a field whose type parameter is instantiated at
//!   the real FrozenArray is rejected
//! rule: `FrozenArray<T>` has no mutating member
//! cites: 4.19, 2.3
//! expect: reject
//! diagnostic: immutable
//! issue: 9282
//! notes: Harvested from the rev-m16 review (corpus-candidates,
//!   rej_frozenarray_real_substituted_into_tp). Single error site: the
//!   indexed assignment in Main. The same program with a read in place of
//!   the write is admitted (checked in the lane scratch, spec-traced as a
//!   read of the real indexer).
module Conf;
// trace: Box declares a type parameter named FrozenArray, which shadows the built-in only inside Box (2.3). In Main, Box<FrozenArray<int>> is instantiated at the real FrozenArray<int>, so b.V has that type, and the type has no mutating member (4.19): the indexed assignment b.V[0] := 5 is rejected. Reading b.V[1] in place of the write is admitted.

public class Box<FrozenArray>
  public V: FrozenArray;
  public constructor(v: FrozenArray)
    this.V := v;
  end constructor;
end Box;

public class Program
  public static method Main(): int
    var b := new Box<FrozenArray<int>>(FrozenArray<int>.From([1, 2]));
    b.V[0] := 5;
    return 0;
  end Main;
end Program;
