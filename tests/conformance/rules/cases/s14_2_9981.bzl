//! case: s14_2_9981
//! doc: spec
//! section: 14.2
//! title: a method signature naming C<W> over an unconstrained class parameter is refused at the naming
//! rule: the constraint is decided at that site, by `P`'s own constraints. `P` satisfies the constraint exactly when its constraints guarantee it at every substitution they admit
//! cites: 14.2
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 10046
//! notes: Harvested from the rev-m65 (#10046) review (probe r02_reject_method_signature)
module Conf;
// trace: the parameter type C<W>? names C at W; W is unconstrained, so it does not guarantee IFoo at every substitution it admits (14.2 case 1): refused at the naming.
public interface IFoo
  method F();
end IFoo;
public class C<T> where T: IFoo
end C;
public class Box<W>
  public method M(x: C<W>?)
  end M;
end Box;
