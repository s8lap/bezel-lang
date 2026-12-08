//! case: s14_2_5814
//! doc: spec
//! section: 14.2
//! title: Math.Min at an explicit nullable interface type argument is rejected
//! rule: A nullable type `MyClass?` or `IFoo?` is distinct from its non-nullable form
//! cites: 14.2, 7.1, 2.2
//! expect: reject
//! diagnostic: constraint
//! notes: IFoo? is distinct from IFoo (7.1) and a null value satisfies no interface
//!   contract, so the written <IFoo?> fails the interface bound of Min. The
//!   result is bound to a local with no member access on the nullable;
//!   <IFoo> in its place compiles (l2_2_5807).
module Conf;
public interface IFoo: IComparable<IFoo>
  method Key(): int;
end IFoo;
public class Node: IFoo
  public V: int;
  public constructor(v: int) this.V := v; end constructor;
  public method Key(): int => this.V;
  public method CompareTo(other: IFoo): int => this.V - other.Key();
end Node;
public class Program
  public static method Main(): int
    using var n1 := new Node(7);
    using var n2 := new Node(6);
    var r := Math.Min<IFoo?>(n1, n2);
    return 0;
  end Main;
end Program;
