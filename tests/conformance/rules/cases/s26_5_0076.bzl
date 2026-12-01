//! case: s26_5_0076
//! doc: spec
//! section: 26.5
//! title: a write to an inherited instance field through a derived type name is rejected
//! rule: the chain resolves against the type's nested types, enum constants and static members, declared or inherited
//! cites: 26.5, 2.7, 22.12
//! expect: reject
//! diagnostic: type name
//! notes: Harvested from the #9915 review (rev-m05m08, probe r03_inherited_instance_field). The chain
//!   resolves against the static members of `Derived`, declared or inherited; `inst` is an inherited
//!   INSTANCE field, so `Derived.inst` supplies nothing and the write names no member. The twin that
//!   writes it through a Derived value is s26_5_0078.
module Conf;

public class Base
  public inst: int;
end Base;

public class Derived: Base
end Derived;

public class Program
  public static method Main()
    Derived.inst := 3;
  end Main;
end Program;
