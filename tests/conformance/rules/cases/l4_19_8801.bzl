//! case: l4_19_8801
//! doc: stdlib
//! section: 4.19
//! title: a write through the indexer of the real FrozenArray, reached by a
//!   type alias, is rejected
//! rule: `FrozenArray<T>` has no mutating member
//! cites: 4.19, 2.3
//! expect: reject
//! diagnostic: immutable
//! issue: 9282
//! notes: Harvested from the rev-m16 review (corpus-candidates,
//!   rej_frozenarray_alias_write).
module Conf;
// trace: FA names the real FrozenArray<int>; no local declaration shadows it. FrozenArray has no mutating member and its indexer is get-only, so the indexed assignment is rejected.

type FA := FrozenArray<int>;

public class Program
  public static method Put(f: FA)
    f[0] := 5;
  end Put;
end Program;
