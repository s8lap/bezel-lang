//! case: s35_12_9984
//! doc: spec
//! section: 35.12
//! title: a user class named like a stdlib type is a class in a choice payload
//! rule: A choice is sendable (§30.14) iff it is value-like and every payload
//!   field's type is sendable
//! cites: 35.12, 35.4, 2.2
//! expect: reject
//! diagnostic: does not satisfy the constraint `where T: sendable`
//! notes: Trace: JsonOptions is the module class here, so the payload is a class reference.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
import System.Interop;
import System.Serialization;
public class S<T> where T: sendable
  public static method Ok(): int => 7;
end S;
public class Klass
  public property V: int := 1;
end Klass;
public class JsonOptions
  public property V: int := 1;
end JsonOptions;
public choice Ch
  A(V: JsonOptions), B;
end Ch;
public class C
  public static method Main(): int
    Console.WriteLine(S<Ch>.Ok());
    return 0;
  end Main;
end C;
