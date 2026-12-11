//! case: s22_6_9601
//! doc: spec
//! section: 22.6
//! title: a generic class's constructors T and long are ambiguous for an int argument at T :=
//!   double
//! rule: two candidates that both require an implicit conversion at the same position are
//!   **equally ranked** there, regardless of which conversion each uses.
//! cites: 22.6, 5.1, 14.1
//! expect: reject
//! diagnostic: ambiguous
//! notes: Harvested from rev-m104 (c1_generic_ctor_ambiguity_cites_instantiation; #10548). The
//!   case pins the ambiguity itself; the wording of the report (substituted signatures cited)
//!   is the diagnostic report's business. Accepting twin is the next case.
module Conf;
// trace: At Box<double> the constructors are (v: double) and (v: long). The argument 5 is an int
//   constant: it needs an implicit conversion to double (widening) and an implicit conversion
//   to long (widening or constant narrowing), neither exact. Both candidates are equally ranked
//   at the position, the constructors of a generic type are not generic candidates so no non-
//   generic preference applies, so the call is ambiguous: a compile error.
public class Box<T>
  public constructor(v: T) end constructor;
  public constructor(v: long) end constructor;
end Box;
public class Program
  public static method Main(): int
    using var a := new Box<double>(5);
    return 0;
  end Main;
end Program;
