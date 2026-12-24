//! case: s30_14_8602
//! doc: spec
//! section: 30.14
//! title: a class inheriting an owned sendable-class field is sendable
//! rule: Class types are sendable iff the class is transfer-closed … Every
//!   instance field, including inherited fields, is: a sendable value type;
//!   `string`- or `Type`-typed; an `owned` field whose declared type,
//!   nullability stripped, is a sendable class type
//! cites: 30.14, 3.6
//! expect: run
//! output: 7
//! notes: rvm-minimax-F review, batch A (#11177) — the accepting twin of
//!   s30_14_8601. The inherited field is `owned` and its declared type is a
//!   sendable class type, so the whole ownership tree under it moves with the
//!   instance and the sealed subclass is sendable.
module Conf;
import System;
public sealed class Klass
  public constructor()
  end constructor;
end Klass;
public abstract class Base
  public owned F: Klass;
  public constructor()
    F := new Klass();
  end constructor;
end Base;
public sealed class Sub: Base
  public constructor() base(); end constructor;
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
