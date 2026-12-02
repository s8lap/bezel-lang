//! case: s14_2_9908
//! doc: spec
//! section: 14.2
//! title: a type parameter whose own bound is the user interface satisfies the same bound
//! rule: whose constraints guarantee conformance to I
//! cites: 14.2
//! expect: accept
//! issue: 10104
//! notes: Harvested from rev-m88 (#10104) (h14). 
module Conf;
// trace: In Wrap<W>, the argument W is a type parameter with W: IEntity, a type-bound constraint naming the very interface Box needs (rule 6), so Box<W> is admitted.

public interface IEntity
  readonly property Id: int;
end IEntity;

public class Box<T> where T: IEntity
end Box;

public class Wrap<W> where W: IEntity
  private _b: Box<W>?;
end Wrap;
