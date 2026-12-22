//! case: s30_14_9958
//! doc: spec
//! section: 30.14
//! title: a generic class that owns itself at another argument is sendable at a sendable one
//! rule: the property is evaluated coinductively (assume the types under test sendable, then check the rules)
//! cites: 30.14
//! expect: run
//! output: ok
module Conf;

import System;
import System.Threading;

public sealed class P<T>
  public property V: T? := null;
  public owned Next: P<string>? := null;
end P;
public class S<T> where T: sendable
end S;
public class Program
  public static method Main(): int
    using var s := new S<P<int>>();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
