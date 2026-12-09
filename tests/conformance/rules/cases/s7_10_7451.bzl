//! case: s7_10_7451
//! doc: spec
//! section: 7.10
//! title: a derived generic class's own bare type-parameter field must be initialized
//! rule: A field or local of bare type `T` under an unconstrained parameter
//! cites: 7.9, 14.2
//! expect: reject
//! diagnostic: non-nullable field
//! issue: 10182
//! notes: the base class's parameter does not make the derived class's own parameter defaultable; harvested from the rev-m02-ff1 review (d01)
module Conf;
public class A<T>
  public a: int := 1;
end A;
public class D<U> : A<U>
  public v: U;
end D;
