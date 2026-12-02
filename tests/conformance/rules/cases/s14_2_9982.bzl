//! case: s14_2_9982
//! doc: spec
//! section: 14.2
//! title: an interface member naming C<W> over an unconstrained interface parameter is refused at the naming
//! rule: the constraint is decided at that site, by `P`'s own constraints. `P` satisfies the constraint exactly when its constraints guarantee it at every substitution they admit
//! cites: 14.2
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 10046
//! notes: Harvested from the rev-m65 (#10046) review (probe r03_reject_interface_member)
module Conf;
// trace: as the method-signature case, in an interface member's return type: W is unconstrained, C<W>? requires W: IFoo, refused at the naming (14.2 case 1).
public interface IFoo
  method F();
end IFoo;
public class C<T> where T: IFoo
end C;
public interface IBox<W>
  method Get(): C<W>?;
end IBox;
