//! case: s14_2_9985
//! doc: spec
//! section: 14.2
//! title: where A: IOrd<A> with IOrd<T> extending IComparable<T> guarantees the self bound at Sorter<A>
//! rule: the constraint is decided at that site, by `P`'s own constraints. `P` satisfies the constraint exactly when its constraints guarantee it at every substitution they admit
//! cites: 14.2
//! expect: accept
//! issue: 10046
//! notes: Harvested from the rev-m65 (#10046) review (probe a03_accept_extending_self_bound)
module Conf;
// trace: Sorter<A> requires A: IComparable<A>. A: IOrd<A> and IOrd<A> extends IComparable<A> (rule 6, an interface extending I), so A guarantees it at every substitution: admitted.
public interface IOrd<T> : IComparable<T>
  method X();
end IOrd;
public class Sorter<T> where T: IComparable<T>
end Sorter;
public class Wrap<A> where A: IOrd<A>
  private _s: Sorter<A>?;
end Wrap;
