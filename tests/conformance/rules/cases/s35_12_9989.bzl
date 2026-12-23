//! case: s35_12_9989
//! doc: spec
//! section: 35.12
//! title: a choice with an ArraySpan payload is not sendable
//! rule: A choice is sendable (§30.14) iff it is value-like and every payload
//!   field's type is sendable
//! cites: 35.12, 35.4
//! expect: reject
//! diagnostic: does not satisfy the constraint `where T: sendable`
//! notes: Trace: ArraySpan<T> is a borrow-bearing record (stdlib 4.15), so Ch is not value-like.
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
public choice Ch
  A(V: ArraySpan<int>), B;
end Ch;
public class C
  public static method Main(): int
    Console.WriteLine(S<Ch>.Ok());
    return 0;
  end Main;
end C;
