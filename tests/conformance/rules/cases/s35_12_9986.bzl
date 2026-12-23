//! case: s35_12_9986
//! doc: spec
//! section: 35.12
//! title: a choice type parameter named Guid is judged by its class argument
//! rule: For a generic type or member, the property is evaluated at each
//!   instantiation, after substituting the type arguments.
//! cites: 35.12, 3.6, 2.2
//! expect: reject
//! diagnostic: does not satisfy the constraint `where T: sendable`
//! notes: Trace: inside Ch<Guid> the name Guid is the parameter; at Ch<Klass> the payload is a class.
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
public choice Ch<Guid>
  A(V: Guid), B;
end Ch;
public class C
  public static method Main(): int
    Console.WriteLine(S<Ch<Klass>>.Ok());
    return 0;
  end Main;
end C;
