//! case: s14_2_9983
//! doc: spec
//! section: 14.2
//! title: where W: IFoo2 with IFoo2 extending IFoo guarantees where T: IFoo at C<W>
//! rule: the constraint is decided at that site, by `P`'s own constraints. `P` satisfies the constraint exactly when its constraints guarantee it at every substitution they admit
//! cites: 14.2
//! expect: accept
//! issue: 10046
//! notes: Harvested from the rev-m65 (#10046) review (probe a01_accept_extending_interface)
module Conf;
// trace: W: IFoo2 and IFoo2 extends IFoo, so every substitution for W conforms to IFoo (Interface conformance rule 6: a type-bound constraint naming an interface extending I). C<W> is satisfied at the naming: admitted.
public interface IFoo
  method F();
end IFoo;
public interface IFoo2 : IFoo
  method G();
end IFoo2;
public class C<T> where T: IFoo
end C;
public class Box<W> where W: IFoo2
  private _b: C<W>?;
end Box;
