//! case: s35_12_9982
//! doc: spec
//! section: 35.12
//! title: a choice with an entry of two value types as payload is sendable
//! rule: A choice is sendable (§30.14) iff it is value-like and every payload
//!   field's type is sendable
//! cites: 35.12, 35.4, 9.7
//! expect: run
//! output: 7
//! issue: 11090
//! notes: Trace: DictionaryEntry<R, DateTime> has only value fields, so Ch is value-like and every payload sendable.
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
public record R(V: int);
public choice Ch
  A(V: DictionaryEntry<R, DateTime>), B;
end Ch;
public class C
  public static method Main(): int
    Console.WriteLine(S<Ch>.Ok());
    return 0;
  end Main;
end C;
