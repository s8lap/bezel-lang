//! case: s14_2_9984
//! doc: spec
//! section: 14.2
//! title: where W: U with U: IFoo guarantees where T: IFoo at C<W>
//! rule: the constraint is decided at that site, by `P`'s own constraints. `P` satisfies the constraint exactly when its constraints guarantee it at every substitution they admit
//! cites: 14.2
//! expect: accept
//! issue: 10046
//! notes: Harvested from the rev-m65 (#10046) review (probe a02_accept_type_parameter_chain)
module Conf;
// trace: W: U, a subtype of U's substitution, and U: IFoo, so every substitution for W conforms to IFoo (rule 6: directly or through a `where T: U` chain). C<W> is admitted.
public interface IFoo
  method F();
end IFoo;
public class C<T> where T: IFoo
end C;
public class Box<U, W> where W: U where U: IFoo
  private _b: C<W>?;
end Box;
