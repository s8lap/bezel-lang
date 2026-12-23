//! case: s35_12_9981
//! doc: spec
//! section: 35.12
//! title: a generic entry payload at a string argument leaves the choice sendable
//! rule: For a generic type or member, the property is evaluated at each
//!   instantiation, after substituting the type arguments.
//! cites: 35.12, 3.6, 35.4
//! expect: run
//! output: 7
//! issue: 11090
//! notes: Trace: Ch<string> has DictionaryEntry<int, string>: value-like and sendable.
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
public choice Ch<T>
  A(V: DictionaryEntry<int, T>), B;
end Ch;
public class C
  public static method Main(): int
    Console.WriteLine(S<Ch<string>>.Ok());
    return 0;
  end Main;
end C;
