//! case: s26_4_9701
//! doc: spec
//! section: 26.4
//! title: an extension block constrained to class types does not apply at a value-type instantiation
//! rule: A `where` clause on the block constrains which instantiations of the extended type the extension applies to.
//! cites: 26.4, 26.5, 14.2, A.3
//! expect: reject
//! diagnostic: no extension method
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe battery2/m26_4_9700_bad). The accepting
//!   twin s26_4_9700 is the same program with the receiver an IFoo<string>.
module Conf;
// trace: In the extended type's argument positions a bare single-segment non-nullable identifier introduces a fresh
// block-level type parameter (26.4), so `T` in `extension IFoo<T>` is the block's own parameter, and an extension
// declaration's production carries the optional generic-constraint list after the extended type (A.3), so `where T:
// class` is grammatical there. `class` names the non-nullable reference types (14.2) and int is not one of them, so the
// clause constrains which instantiations of the extended type the extension applies to (26.4): the block does not apply
// at the receiver IFoo<int>. The name `M` is then supplied by neither an instance member nor any extension block
// (26.5), so the access names no member and is a compile error at the name. The accepting twin s26_4_9700 is the same
// program with the receiver an IFoo<string>: string IS a non-nullable reference type, so the block applies there, M runs
// and returns 42.
public interface IFoo<T>
end IFoo;
extension IFoo<T> where T: class
  public method M(): int => 42;
end;
public class Foo: IFoo<int>
  public constructor() end constructor;
end Foo;
public class Program
  public static method Main()
    using var foo := new Foo();
    var f: IFoo<int> := foo;
    Console.WriteLine(f.M());
  end Main;
end Program;
