//! case: s26_4_9700
//! doc: spec
//! section: 26.4
//! title: an extension block may carry a where clause on its block-level type parameter
//! rule: A `where` clause on the block constrains which instantiations of the extended type the
//!   extension applies to.
//! cites: 26.4, 14.2, A.3
//! expect: run
//! stdout: 42
//! notes: Harvested from the #10636/#10637 review (r46-rev-m162, probe extension_where_declared_param_admitted).
module Conf;
// trace: In the extended type's argument positions a bare single-segment non-nullable identifier introduces a fresh block-level type parameter (26.4), so `T` in `extension IFoo<T>` is the block's own parameter; an extension declaration's production carries the optional generic-constraint list after the extended type (A.3), so `where T: class` is grammatical there, and `class` names the non-nullable reference types (14.2). The clause constrains which instantiations of the extended type the extension applies to (26.4): the receiver here is `IFoo<string>`, and string is one of the non-nullable reference types, so the block applies and its member M runs, returning 42.
public interface IFoo<T>
end IFoo;
extension IFoo<T> where T: class
  public method M(): int => 42;
end;
public class Foo: IFoo<string>
  public constructor() end constructor;
end Foo;
public class Program
  public static method Main()
    using var foo := new Foo();
    var f: IFoo<string> := foo;
    Console.WriteLine(f.M());
  end Main;
end Program;
