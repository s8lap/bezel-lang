//! case: s35_12_9980
//! doc: spec
//! section: 35.12
//! title: a choice with a Ptr payload is sendable
//! rule: value-type rule computes Ptr<T> sendable
//! cites: 35.12, 32.12
//! expect: run
//! output: 7
//! issue: 11090
//! notes: Trace: Ptr<int> is sendable and not a borrow, so Ch is.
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
  A(V: Ptr<int>), B;
end Ch;
public class C
  public static method Main(): int
    Console.WriteLine(S<Ch>.Ok());
    return 0;
  end Main;
end C;
