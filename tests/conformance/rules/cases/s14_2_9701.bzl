//! case: s14_2_9701
//! doc: spec
//! section: 14.2
//! title: a class implementing IBox<int> does not satisfy `where S: IBox<string>`
//! rule: Non-nullable types conforming to `IFoo`: classes implementing it, records and enums implementing
//!   it, interfaces extending it
//! cites: 14.2, 14.1
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! notes: Harvested from rev-m116 (cand_bound_names_type_arg_reject; #10454 reviewed: the diagnostic names
//!   the bound with its type arguments, which the corpus does not gate). The case pins the rejection
//!   itself. Accepting twin: `where S: IBox<int>`.
module Conf;
// trace: Foo<int> lists IBox<int> in its inheritance clause (U := int); `where S: IBox<string>` admits types conforming to IBox<string>; Foo<int> conforms to IBox<int> only (§14.2 Interface conformance rule 1: the interface it lists), a different instantiation, so S := Foo<int> fails the constraint: compile error at the call.
public interface IBox<T>
  method Get(): T;
end IBox;
public class Foo<U>(u: U): IBox<U>
  public method Get(): U => u;
end Foo;
public class P
  public static method W<S>(a: S): int where S: IBox<string>
    return 0;
  end W;
end P;
public class Program
  public static method Main(): int
    var r := P.W<Foo<int>>(new Foo<int>(1));
    return r;
  end Main;
end Program;
