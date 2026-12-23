//! case: s35_12_9987
//! doc: spec
//! section: 35.12
//! title: a generic entry payload is judged by the type argument: a class refuses
//! rule: For a generic type or member, the property is evaluated at each
//!   instantiation, after substituting the type arguments.
//! cites: 35.12, 3.6, 35.4
//! expect: reject
//! diagnostic: does not satisfy the constraint `where T: sendable`
//! notes: Trace: Ch<Klass> has a DictionaryEntry<int, Klass> payload, borrow-bearing.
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
    Console.WriteLine(S<Ch<Klass>>.Ok());
    return 0;
  end Main;
end C;
