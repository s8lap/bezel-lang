//! case: s30_14_8601
//! doc: spec
//! section: 30.14
//! title: a class inheriting a non-owned class-typed field is not sendable
//! rule: Class types are sendable iff the class is transfer-closed … Every
//!   instance field, including inherited fields, is: a sendable value type;
//!   `string`- or `Type`-typed; an `owned` field whose declared type,
//!   nullability stripped, is a sendable class type
//! cites: 30.14, 3.6
//! expect: reject
//! diagnostic: owned
//! notes: rvm-minimax-F review, batch A (#11177). The field is declared by the
//!   base class and inherited by the sealed subclass, so the subclass's own
//!   surface hides it while the transfer-closed test weighs it: a
//!   class-typed field that is not `owned` is a borrow of an origin-domain
//!   object and the class is not sendable. The accepting twin is s30_14_8602.
module Conf;
import System;
public class Klass
  public constructor()
  end constructor;
end Klass;
public abstract class Base
  private F: Klass? := null;
end Base;
public sealed class Sub: Base
end Sub;
public class Chk<T> where T: sendable
  public static method Ok(): int => 7;
end Chk;
public class Program
  public static method Main(): int
    Console.WriteLine(Chk<Sub>.Ok());
    return 0;
  end Main;
end Program;
