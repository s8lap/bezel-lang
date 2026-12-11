//! case: s22_3_9603
//! doc: spec
//! section: 22.3
//! title: a ref argument over a getter-only indexer of a type parameter's bound is rejected
//! rule: A `ref` or `out` argument must be an **assignable storage location**
//! cites: 22.3, 14.2, 23.4
//! expect: reject
//! diagnostic: setter
//! notes: Harvested from rev-m89 (s22_3_cand_tparam_indexer_readonly_reject; #10545). The
//!   accepting twin is the ref run case over a read-write indexer with the same Box shape.
module Conf;
// trace: IGet declares a readonly indexer, so V[0] through T: IGet is read-only and not an
//   assignable storage location (no setter exists to write back through); Program.Inc(ref
//   this.V[0]) is therefore a compile error. The read-write twin (case ref over IBox) is
//   admitted. No other ground: Inc takes an int ref, the location's declared type is int, not a
//   type parameter; Program has no Main and the file is a library.
public interface IGet
  readonly property [i: int]: int;
end IGet;
public class Box<T> where T: IGet
  public V: T;
  public constructor(v: T) this.V := v; end constructor;
  public method Bump(): int
    Program.Inc(ref this.V[0]);
    return 0;
  end Bump;
end Box;
public class Program
  public static method Inc(ref x: int) x := x + 1; end Inc;
end Program;
