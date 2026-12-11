//! case: s14_2_9702
//! doc: spec
//! section: 14.2
//! title: a class implementing IPair<int, int> does not satisfy a bound naming two type arguments
//! rule: Non-nullable types conforming to `IFoo`: classes implementing it, records and enums implementing
//!   it, interfaces extending it
//! cites: 14.2, 14.1
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! notes: Harvested from rev-m116 (cand_bound_names_type_arg_nested_reject; #10454 reviewed: the
//!   diagnostic names the bound with its type arguments, which the corpus does not gate). The case
//!   pins the rejection itself. Accepting twin: `where S: IPair<int, int>`.
module Conf;
// trace: Foo<int> lists IPair<int, int>; the bound is IPair<int, Dictionary<string, long>>, whose second type argument differs; conformance is to the listed instantiation only (§14.2 Interface conformance rule 1), so Foo<int> does not conform and S := Foo<int> fails the constraint: compile error at the call.
public interface IPair<A, B>
  method First(): A;
end IPair;
public class Foo<U>(u: U): IPair<U, U>
  public method First(): U => u;
end Foo;
public class P
  public static method X<S>(a: S): int where S: IPair<int, Dictionary<string, long>>
    return 0;
  end X;
end P;
public class Program
  public static method Main(): int
    var b := P.X<Foo<int>>(new Foo<int>(1));
    return b;
  end Main;
end Program;
