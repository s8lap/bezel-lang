//! case: s35_12_9983
//! doc: spec
//! section: 35.12
//! title: a record payload that holds an entry of a class makes the choice non-sendable
//! rule: A choice is sendable (§30.14) iff it is value-like and every payload
//!   field's type is sendable
//! cites: 35.12, 35.4, 9.7
//! expect: reject
//! diagnostic: does not satisfy the constraint `where T: sendable`
//! notes: Trace: R is borrow-bearing through its entry field, so Ch holds borrows.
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
public record R(V: DictionaryEntry<int, Klass>);
public choice Ch
  A(V: R), B;
end Ch;
public class C
  public static method Main(): int
    Console.WriteLine(S<Ch>.Ok());
    return 0;
  end Main;
end C;
