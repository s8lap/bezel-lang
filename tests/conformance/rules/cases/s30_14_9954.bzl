//! case: s30_14_9954
//! doc: spec
//! section: 30.14
//! title: a generic closed hierarchy that owns its root is sendable
//! rule: or it is `closed` and every class in its module-closed hierarchy is itself transfer-closed (then the whole closed hierarchy is sendable)
//! cites: 30.14, 12.5
//! expect: run
//! output: ok
module Conf;

import System;
import System.Threading;

public closed class R<T>
end R;
public sealed class L<T>: R<T>
  public owned Next: R<T>? := null;
end L;
public class S<T> where T: sendable
end S;
public class Program
  public static method Main(): int
    using var s := new S<R<int>>();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
